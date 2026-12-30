// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/remote_host.h"

#include "core/large_text.h"
#include "core/remote_path.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <csignal>
#include <cstring>
#include <poll.h>
#include <ranges>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <tuple>
#include <unistd.h>

namespace ord {
namespace {

using namespace std::chrono_literals;
using Kind = RemoteError::Kind;

constexpr std::size_t longest_errors = 16UZ * 1024;
constexpr std::size_t together = 32; // folders that one step of index() reads

std::string random_name() {
    std::array<unsigned char, 10> random{};
    static_cast<void>(!::getrandom(random.data(), random.size(), 0));
    std::string name;
    for (const unsigned char byte : random) {
        name.push_back(static_cast<char>('a' + (byte % 26)));
    }
    return name;
}

std::string folder_of(const std::string& path) {
    const std::size_t slash = path.rfind('/');
    return slash == 0 || slash == std::string::npos ? "/" : path.substr(0, slash);
}

std::string name_of(const std::string& path) {
    return path.substr(path.rfind('/') + 1);
}

std::string joined(const std::string& folder, std::string_view name) {
    return (folder == "/" ? folder : folder + "/") + std::string(name);
}

FileStamp stamp_from(const SftpAttributes& attributes) {
    // The protocol has only seconds, and no number of the file.
    return {.device = 1,
            .inode = 0,
            .size = attributes.size.value_or(0),
            .modified_s = attributes.times ? attributes.times->second : 0,
            .modified_ns = 0};
}

// The second word of a line of "ls -l"
std::optional<int> links_of(std::string_view line) {
    const std::size_t space = line.find(' ');
    if (space == std::string_view::npos) {
        return std::nullopt;
    }
    line = line.substr(std::min(line.size(), line.find_first_not_of(' ', space)));
    int links = 0;
    const auto [end, error] = std::from_chars(line.data(), line.data() + line.size(), links);
    return error == std::errc() && links > 0 ? std::optional(links) : std::nullopt;
}

// For a shell of POSIX
std::string for_shell(std::string_view text) {
    std::string result = "'";
    for (const char each : text) {
        if (each == '\'') {
            result += "'\\''";
        } else {
            result += each;
        }
    }
    return result + "'";
}

// The line of ssh that says what is wrong: the last one that is not only a remark.
std::string last_line(std::string_view errors) {
    std::string result;
    for (const auto part : std::views::split(errors, '\n')) {
        std::string_view line(part.begin(), part.end());
        while (line.ends_with('\r') || line.ends_with(' ')) {
            line.remove_suffix(1);
        }
        if (line.empty() || line.starts_with("Warning:") || line.starts_with("**") ||
            line.starts_with("@@") || line.starts_with("Connection closed") ||
            line.starts_with("Permission denied, please")) {
            if (result.empty() && line.starts_with("Connection closed")) {
                result = line;
            }
            continue;
        }
        result = line.starts_with("ssh: ") ? line.substr(5) : line;
    }
    return result;
}

} // namespace

// ---------------------------------------------------------------- process

SshProcess::SshProcess(std::vector<std::string> words, const std::vector<std::string>& more) {
    std::array<int, 2> ends{};
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends.data()) != 0) {
        return;
    }
    socket_ = ends[0];
    // In the memory, so that nobody must read it at once
    errors_ = ::memfd_create("ord-ssh-errors", MFD_CLOEXEC);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, ends[1], STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&actions, ends[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, errors_, STDERR_FILENO);
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    // Without a terminal, and with the signals as a program expects them
    sigset_t signals;
    sigemptyset(&signals);
    posix_spawnattr_setsigmask(&attributes, &signals);
    sigaddset(&signals, SIGPIPE);
    posix_spawnattr_setsigdefault(&attributes, &signals);
    posix_spawnattr_setflags(&attributes,
                             POSIX_SPAWN_SETSID | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    std::vector<char*> arguments;
    arguments.reserve(words.size() + 1);
    for (std::string& word : words) {
        arguments.push_back(word.data());
    }
    arguments.push_back(nullptr);
    std::vector<std::string> own = more;
    std::vector<char*> environment;
    for (char** each = environ; *each != nullptr; ++each) {
        // Libraries for Ord are not for ssh.
        const std::string_view name(*each);
        if (!name.starts_with("LD_") && !name.starts_with("SSH_ASKPASS")) {
            environment.push_back(*each);
        }
    }
    for (std::string& each : own) {
        environment.push_back(each.data());
    }
    environment.push_back(nullptr);
    if (::posix_spawnp(&child_, arguments[0], &actions, &attributes, arguments.data(),
                       environment.data()) != 0) {
        child_ = -1;
    }
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    ::close(ends[1]);
}

SshProcess::~SshProcess() {
    if (socket_ >= 0) {
        ::shutdown(socket_, SHUT_RDWR);
    }
    if (child_ > 0) {
        // The end of its input ends ssh. One that asks or connects needs the signal.
        ::kill(child_, SIGTERM);
        int status = 0;
        for (int i = 0; i < 100; ++i) {
            if (::waitpid(child_, &status, WNOHANG) != 0) {
                child_ = -1;
                break;
            }
            ::usleep(10'000);
        }
        if (child_ > 0) {
            ::kill(child_, SIGKILL);
            ::waitpid(child_, &status, 0);
        }
    }
    if (socket_ >= 0) {
        ::close(socket_);
    }
    if (errors_ >= 0) {
        ::close(errors_);
    }
}

bool SshProcess::send(std::string_view bytes) const {
    while (!bytes.empty()) {
        const ssize_t sent = ::send(socket_, bytes.data(), bytes.size(), MSG_NOSIGNAL);
        if (sent < 0 && errno == EINTR) {
            continue;
        }
        if (sent <= 0) {
            return false;
        }
        bytes.remove_prefix(static_cast<std::size_t>(sent));
    }
    return true;
}

bool SshProcess::receive(std::span<char> bytes) const {
    while (!bytes.empty()) {
        const ssize_t got = ::recv(socket_, bytes.data(), bytes.size(), 0);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got <= 0) {
            return false;
        }
        bytes = bytes.subspan(static_cast<std::size_t>(got));
    }
    return true;
}

std::optional<std::string> SshProcess::receive_some(std::chrono::milliseconds wait) const {
    pollfd ready{.fd = socket_, .events = POLLIN, .revents = 0};
    if (::poll(&ready, 1, static_cast<int>(wait.count())) <= 0) {
        return std::string();
    }
    std::string bytes(4096, '\0');
    const ssize_t got = ::recv(socket_, bytes.data(), bytes.size(), 0);
    if (got <= 0) {
        return std::nullopt;
    }
    bytes.resize(static_cast<std::size_t>(got));
    return bytes;
}

std::string SshProcess::receive_all() const {
    std::string all;
    while (const auto part = receive_some(std::chrono::minutes(5))) {
        if (part->empty()) {
            break;
        }
        all += *part;
    }
    return all;
}

void SshProcess::end_input() const {
    ::shutdown(socket_, SHUT_WR);
}

bool SshProcess::alive() const {
    char next = 0;
    const ssize_t got = ::recv(socket_, &next, 1, MSG_PEEK | MSG_DONTWAIT);
    return socket_ >= 0 && got != 0 && (got > 0 || errno == EAGAIN || errno == EWOULDBLOCK);
}

void SshProcess::stop() const {
    ::shutdown(socket_, SHUT_RDWR);
    if (child_ > 0) {
        ::kill(child_, SIGTERM); // It is not waited for before the destructor, so this is the one.
    }
}

std::string SshProcess::errors() const {
    std::string text(longest_errors, '\0');
    const off_t size = ::lseek(errors_, 0, SEEK_CUR); // The place of the program is shared.
    const off_t from = std::max<off_t>(0, size - static_cast<off_t>(longest_errors));
    const ssize_t got = ::pread(errors_, text.data(), text.size(), from);
    text.resize(got > 0 ? static_cast<std::size_t>(got) : 0);
    return text;
}

// ---------------------------------------------------------------- connection

RemoteHost::RemoteHost(std::string name, SshTools tools, User user)
    : name_(std::move(name)), tools_(std::move(tools)), user_(std::move(user)) {
    std::string folder = (tools_.runtime / "ord-ssh-XXXXXX").string();
    if (::mkdtemp(folder.data()) != nullptr) {
        folder_ = folder;
        server_ = std::make_unique<SshAskServer>(
            folder_ / "ask",
            [this](const SshQuestion& question, const std::function<bool()>& gone) {
                return answer(question, gone);
            });
    }
}

void RemoteHost::close() {
    closed_ = true;
    cancel();
}

RemoteHost::~RemoteHost() {
    close();
    server_.reset();
    sudo_ = {};
    files_ = {};
    if (!folder_.empty()) {
        std::error_code ignored;
        std::filesystem::remove_all(folder_, ignored);
    }
}

void RemoteHost::cancel() {
    cancelled_ = true;
    const std::scoped_lock lock(running_mutex_);
    for (const auto& each : running_) {
        if (const auto process = each.lock()) {
            process->stop();
        }
    }
}

void RemoteHost::track(const std::shared_ptr<SshProcess>& process) {
    const std::scoped_lock lock(running_mutex_);
    std::erase_if(running_, [](const auto& each) { return each.expired(); });
    if (cancelled_) {
        process->stop();
    }
    running_.push_back(process);
}

std::shared_ptr<SshProcess> RemoteHost::start(const std::vector<std::string>& options,
                                              const std::vector<std::string>& command) {
    std::vector<std::string> words = tools_.ssh;
    words.append_range(options);
    words.emplace_back("--");
    // An address of IPv6 is in brackets only where a path follows.
    const std::size_t open = name_.find('[');
    std::string host = name_;
    if (open != std::string::npos && host.ends_with(']')) {
        host.pop_back();
        host.erase(open, 1);
    }
    words.push_back(host);
    words.append_range(command);
    auto process = std::make_shared<SshProcess>(
        std::move(words), std::vector<std::string>{"SSH_ASKPASS=" + tools_.askpass.string(),
                                                   "SSH_ASKPASS_REQUIRE=force",
                                                   "ORD_ASK=" + (folder_ / "ask").string()});
    track(process);
    return process;
}

// The configuration of the user decides. Ord fills in only what it leaves open.
void RemoteHost::read_settings() {
    if (settings_read_) {
        return;
    }
    const auto process = start({"-G"}, {});
    const std::string all = process->receive_all();
    std::map<std::string, std::string, std::less<>> settings;
    for (const auto part : std::views::split(all, '\n')) {
        const std::string_view line(part.begin(), part.end());
        const std::size_t space = line.find(' ');
        if (space != std::string_view::npos) {
            settings.emplace(line.substr(0, space), line.substr(space + 1));
        }
    }
    if (settings.empty()) {
        return; // Then ssh says what is wrong when it connects.
    }
    settings_read_ = true;
    const auto open = [&](std::string_view name, std::string_view nothing) {
        const auto found = settings.find(name);
        return found == settings.end() || found->second == nothing;
    };
    if (open("connecttimeout", "none")) {
        options_.insert(options_.end(), {"-o", "ConnectTimeout=20"});
    }
    if (open("serveraliveinterval", "0")) {
        options_.insert(options_.end(), {"-o", "ServerAliveInterval=15"});
    }
    if (open("controlpath", "none")) { // so that sudo needs no second sign-in
        options_.insert(options_.end(),
                        {"-o", "ControlMaster=auto", "-o",
                         "ControlPath=" + (folder_ / "c").string(), "-o", "ControlPersist=no"});
    }
    if (const auto found = settings.find("numberofpasswordprompts"); found != settings.end()) {
        std::from_chars(found->second.data(), found->second.data() + found->second.size(),
                        most_attempts_);
    }
}

std::optional<std::string> RemoteHost::answer(const SshQuestion& question,
                                              const std::function<bool()>& gone) {
    const std::string id =
        std::to_string(static_cast<int>(question.kind)) + question.subject + "\n" + question.text;
    int attempt = 0;
    if (question.can_keep()) {
        const std::unique_lock lock(answers_mutex_);
        Given& given = given_[id];
        given.question = question;
        attempt = ++given.attempt;
        given.keep = false;
        given.text.clear();
        if (const auto known = known_.find(id); known != known_.end() && attempt == 1) {
            given.text = known->second;
            return known->second;
        }
        known_.erase(id); // It was wrong.
    }
    if (attempt == 1 && user_.find) {
        if (const auto kept = user_.find(question)) {
            const std::scoped_lock lock(answers_mutex_);
            given_[id].text = *kept;
            return kept;
        }
    }
    const auto reply = user_.ask ? user_.ask(question, gone) : std::nullopt;
    if (!reply) {
        if (question.kind != SshQuestion::Kind::Notice && !gone()) {
            cancel();
        }
        return std::nullopt;
    }
    if (question.can_keep()) {
        const std::scoped_lock lock(answers_mutex_);
        given_[id].text = reply->text;
        given_[id].keep = reply->keep;
    }
    return reply->text;
}

RemoteError RemoteHost::why(const SshProcess& process) const {
    const std::string errors = process.errors();
    RemoteError error{.kind = Kind::Unreachable, .detail = last_line(errors)};
    if (cancelled_) {
        error.kind = Kind::Cancelled;
    } else if (errors.contains("IDENTIFICATION HAS CHANGED")) {
        error.kind = Kind::HostKeyChanged;
    } else if (errors.contains("Permission denied (") ||
               errors.contains("Too many authentication failures")) {
        error.kind = Kind::SignIn;
    } else if (errors.contains("subsystem request failed")) {
        error.kind = Kind::NoSftp;
    }
    return error;
}

RemoteResult<RemoteHost::Channel*> RemoteHost::channel(bool sudo) {
    if (files_.process != nullptr && !files_.process->alive()) {
        drop(files_);
    }
    const auto sftp_of = [](const std::shared_ptr<SshProcess>& process) {
        return std::make_unique<Sftp>(SftpChannel{
            .send = [process](std::string_view bytes) { return process->send(bytes); },
            .receive = [process](std::span<char> bytes) { return process->receive(bytes); }});
    };
    if (files_.process == nullptr) {
        if (server_ == nullptr || !server_->works()) {
            return std::unexpected(
                RemoteError{.kind = Kind::Failed, .detail = "No folder for sockets"});
        }
        read_settings();
        {
            const std::scoped_lock lock(answers_mutex_);
            given_.clear();
        }
        std::vector<std::string> options = options_;
        options.insert(options.end(), {"-T", "-x", "-a", "-o", "ClearAllForwardings=yes", "-o",
                                       "PermitLocalCommand=no", "-o", "RemoteCommand=none", "-s"});
        auto process = start(options, {"sftp"});
        auto sftp = sftp_of(process);
        if (const auto started = sftp->start(); !started) {
            // Its last words come before its end.
            process->end_input();
            process->receive_all();
            RemoteError error = why(*process);
            if (error.kind == Kind::Unreachable && started.error().code == SftpError::Broken) {
                error = {.kind = Kind::NoSftp, .detail = {}};
            }
            return std::unexpected(std::move(error));
        }
        files_ = {.process = std::move(process), .sftp = std::move(sftp), .number = ++connections_};
        connected_ = true;
        std::vector<Given> right;
        {
            const std::scoped_lock lock(answers_mutex_);
            for (const auto& [id, given] : given_) {
                // After the last try, something else can have opened the door.
                if (!given.text.empty() && given.attempt < most_attempts_) {
                    known_[id] = given.text;
                    if (given.keep) {
                        right.push_back(given);
                    }
                }
            }
            given_.clear();
        }
        for (const Given& each : right) {
            if (user_.keep) {
                user_.keep(each.question, each.text);
            }
        }
    }
    if (!sudo) {
        return &files_;
    }
    if (sudo_.process != nullptr && !sudo_.process->alive()) {
        drop(sudo_);
    }
    if (sudo_.process == nullptr) {
        // The server for files, as the administrator. Its place depends on the system.
        const std::string mark = random_name();
        std::vector<std::string> options = options_;
        options.insert(options.end(), {"-T", "-x", "-a", "-o", "ClearAllForwardings=yes", "-o",
                                       "PermitLocalCommand=no", "-o", "RemoteCommand=none"});
        auto process = start(
            options,
            {"exec sh -c 'for s in /usr/lib/openssh/sftp-server "
             "/usr/libexec/openssh/sftp-server /usr/lib/ssh/sftp-server /usr/libexec/sftp-server "
             "/usr/libexec/ssh/sftp-server /usr/lib/misc/sftp-server "
             "/usr/lib64/misc/sftp-server /usr/local/libexec/sftp-server "
             "/run/current-system/sw/libexec/sftp-server; do if [ -x \"$s\" ]; then "
             "exec sudo -S -p ask-" +
             mark + " sh -c \"echo go-" + mark + "; exec $s\"; fi; done; echo no-" + mark + "'"});
        const auto started = [&] -> RemoteResult<void> {
            std::string output;
            std::size_t asked = 0;
            int attempt = 0;
            while (true) {
                const auto more = process->receive_some(50ms);
                if (more) {
                    output += *more;
                }
                if (output.contains("no-" + mark)) {
                    return std::unexpected(RemoteError{.kind = Kind::NoSudo, .detail = {}});
                }
                if (output.contains("go-" + mark + "\n")) {
                    return {};
                }
                const std::string errors = process->errors();
                if (!more) {
                    if (cancelled_) {
                        return std::unexpected(RemoteError{.kind = Kind::Cancelled, .detail = {}});
                    }
                    std::string detail;
                    for (const auto part : std::views::split(errors, '\n')) {
                        const std::string line(part.begin(), part.end());
                        if (!line.empty() && !line.contains(mark)) {
                            detail = line;
                        }
                    }
                    return std::unexpected(RemoteError{.kind = Kind::NoSudo, .detail = detail});
                }
                if (const std::size_t at = errors.find("ask-" + mark, asked);
                    at != std::string::npos) {
                    asked = at + 1;
                    const SshQuestion question{.kind = SshQuestion::Kind::Sudo,
                                               .text = ++attempt > 1 ? "again" : "",
                                               .subject = name_,
                                               .fingerprint = {},
                                               .key_type = {}};
                    const auto reply = user_.ask
                                           ? user_.ask(question, [&] { return !process->alive(); })
                                           : std::nullopt;
                    if (!reply || reply->text.contains('\n')) {
                        return std::unexpected(RemoteError{.kind = Kind::Cancelled, .detail = {}});
                    }
                    process->send(reply->text + "\n");
                }
            }
        }();
        if (!started) {
            return std::unexpected(started.error());
        }
        auto sftp = sftp_of(process);
        if (!sftp->start()) {
            return std::unexpected(RemoteError{.kind = Kind::NoSudo, .detail = {}});
        }
        sudo_ = {.process = std::move(process), .sftp = std::move(sftp), .number = ++connections_};
    }
    return &sudo_;
}

void RemoteHost::drop(Channel& channel) {
    if (&channel == &files_) {
        connected_ = false;
        sudo_ = {}; // It uses the same connection.
    }
    channel = {};
}

RemoteError RemoteHost::map(const SftpError& error, const Channel& channel) const {
    switch (error.code) {
    case SftpError::NoSuchFile:
        return {.kind = Kind::NotFound, .detail = error.message};
    case SftpError::NoPermission:
        return {.kind = Kind::NoPermission, .detail = error.message};
    case SftpError::Lost:
    case SftpError::Broken: {
        RemoteError result{.kind = cancelled_ ? Kind::Cancelled : Kind::Lost, .detail = {}};
        if (channel.process != nullptr && result.kind == Kind::Lost) {
            result.detail = last_line(channel.process->errors());
        }
        return result;
    }
    default:
        return {.kind = Kind::Failed, .detail = error.message};
    }
}

RemoteResult<void>
RemoteHost::with(bool sudo, const std::function<SftpResult<void>(Sftp&, std::uint64_t)>& use) {
    const std::scoped_lock lock(mutex_);
    if (closed_) {
        return std::unexpected(RemoteError{.kind = Kind::Cancelled, .detail = {}});
    }
    cancelled_ = false;
    const auto open = channel(sudo);
    if (!open) {
        return std::unexpected(open.error());
    }
    const auto done = use(*(*open)->sftp, (*open)->number);
    if (!done) {
        RemoteError error = map(done.error(), **open);
        if (error.kind == Kind::Lost || error.kind == Kind::Cancelled) {
            drop(**open);
        }
        return std::unexpected(std::move(error));
    }
    return {};
}

RemoteResult<void> RemoteHost::connect(bool sudo) {
    return with(sudo, [](Sftp&, std::uint64_t) { return SftpResult<void>(); });
}

void RemoteHost::end_sudo() {
    const std::scoped_lock lock(mutex_);
    sudo_ = {};
}

// ---------------------------------------------------------------- files

namespace {

SftpResult<std::string> resolve(Sftp& sftp, const std::string& path) {
    if (path.starts_with('/')) {
        return path;
    }
    // A connection starts in the home folder.
    return sftp.real_path(".").transform([&](const std::string& home) {
        const std::string_view rest = std::string_view(path).substr(path.starts_with("~/") ? 2
                                                                    : path == "~"          ? 1
                                                                                           : 0);
        return rest.empty() ? home : plain_remote_path(joined(home, rest));
    });
}

} // namespace

RemoteResult<std::string> RemoteHost::real_path(const std::string& path) {
    std::string result;
    const auto done = with(false, [&](Sftp& sftp, std::uint64_t) {
        return resolve(sftp, path).transform([&](std::string real) { result = std::move(real); });
    });
    return done.transform([&] { return result; });
}

RemoteResult<RemoteFile> RemoteHost::load(const std::string& path, bool sudo) {
    RemoteFile file;
    const auto done = with(sudo, [&](Sftp& sftp, std::uint64_t) -> SftpResult<void> {
        const auto real = resolve(sftp, path);
        if (!real) {
            return std::unexpected(real.error());
        }
        file.path = *real;
        const auto found = sftp.stat(file.path);
        if (!found) {
            if (found.error().code == SftpError::NoSuchFile) {
                // Also if its folder is missing, which would only show at the save.
                const auto folder = sftp.stat(folder_of(file.path));
                if (folder && folder->is_folder()) {
                    return {};
                }
            }
            return std::unexpected(found.error());
        }
        file.size = found->size.value_or(0);
        if (found->is_folder()) {
            file.kind = RemoteFile::Kind::Folder;
            return {};
        }
        if (!found->is_file()) { // a device or a pipe, which can wait for ever
            return std::unexpected(
                SftpError{.code = SftpError::Failure, .message = "Not a regular file"});
        }
        const auto handle = sftp.open(file.path, Sftp::Read);
        if (!handle) {
            return std::unexpected(handle.error());
        }
        const auto now = sftp.stat_handle(*handle);
        std::string first;
        SftpResult<void> read = sftp.read(*handle, 0, 8192, [&](std::string_view bytes) {
            first += bytes;
            return true;
        });
        file.size = now ? now->size.value_or(0) : file.size;
        file.content.stamp = stamp_from(now ? *now : *found);
        if (read && file.size >= large_file_size) {
            const bool zeros = first.contains('\0');
            file.kind = zeros ? RemoteFile::Kind::Binary : RemoteFile::Kind::Large;
        } else if (read) {
            std::size_t capacity = std::max<std::size_t>(file.size, first.size()) + 1;
            std::shared_ptr<char[]> data = std::make_shared_for_overwrite<char[]>(capacity);
            std::size_t used = 0;
            const auto add = [&](std::string_view bytes) {
                if (used + bytes.size() > capacity) { // It grew, or has no size, as in /proc.
                    capacity = ((used + bytes.size()) * 2) + 4096;
                    auto larger = std::make_shared_for_overwrite<char[]>(capacity);
                    std::memcpy(larger.get(), data.get(), used);
                    data = std::move(larger);
                }
                std::memcpy(data.get() + used, bytes.data(), bytes.size());
                used += bytes.size();
                return used < 2 * large_file_size;
            };
            add(first);
            read = sftp.read(*handle, first.size(), UINT64_MAX, add);
            if (read) {
                DecodedText decoded =
                    decode_text(std::shared_ptr<const char>(data, data.get()), used);
                file.kind = decoded.binary ? RemoteFile::Kind::Binary : RemoteFile::Kind::Text;
                file.content.binary = decoded.binary;
                file.content.format = decoded.format;
                file.content.text = std::move(decoded.text);
            }
        }
        const auto closed = sftp.close(*handle);
        return read ? closed : read;
    });
    if (!done) {
        return std::unexpected(done.error());
    }
    return file;
}

RemoteResult<FileStamp> RemoteHost::stamp(const std::string& path, bool sudo) {
    FileStamp stamp;
    const auto done = with(sudo, [&](Sftp& sftp, std::uint64_t) -> SftpResult<void> {
        const auto found = sftp.stat(path);
        if (found) {
            stamp = stamp_from(*found);
        } else if (found.error().code != SftpError::NoSuchFile) {
            return std::unexpected(found.error());
        }
        return {};
    });
    return done.transform([&] { return stamp; });
}

bool RemoteHost::run_script(const std::string& script) {
    std::vector<std::string> options = options_;
    options.insert(options.end(), {"-T", "-x", "-a", "-o", "ClearAllForwardings=yes", "-o",
                                   "PermitLocalCommand=no", "-o", "RemoteCommand=none"});
    const auto process = start(options, {"exec sh -s"});
    const std::string mark = random_name();
    process->send(script + " && echo done-" + mark + "\n");
    process->end_input();
    return process->receive_all().contains("done-" + mark);
}

// Puts the content of a file into another one, which stays the same file.
SftpResult<void> RemoteHost::copy_into(Sftp& sftp, const std::string& from, const std::string& to,
                                       std::string_view bytes, bool& keep_copy) {
    const auto target = sftp.open(to, Sftp::Write);
    if (!target) {
        return std::unexpected(target.error());
    }
    keep_copy = !from.empty(); // from here on, the old content can be damaged
    SftpResult<void> done;
    bool copied = false;
    if (!from.empty() && sftp.has("copy-data")) { // on the host, so it needs no connection
        if (const auto source = sftp.open(from, Sftp::Read)) {
            done = sftp.copy(*source, *target);
            copied = done.has_value();
            std::ignore = sftp.close(*source);
        }
    } else if (!from.empty() && &sftp == files_.sftp.get()) {
        copied = run_script("cat < " + for_shell(from) + " > " + for_shell(to));
    }
    if (!copied) {
        done = sftp.write(*target, 0, bytes);
        if (const auto rest = sftp.flush(); done && !rest) {
            done = rest;
        }
    }
    if (done) {
        done = sftp.set(*target, {.size = bytes.size(), .owner = {}, .mode = {}, .times = {}});
    }
    if (done) {
        done = sftp.sync(*target);
    }
    const auto closed = sftp.close(*target);
    done = done ? closed : done;
    keep_copy = keep_copy && !done;
    return done;
}

SftpResult<FileStamp> RemoteHost::write(Sftp& sftp, const std::string& path, std::string_view bytes,
                                        const std::optional<FileStamp>& expected, bool& changed) {
    // A link stays: its target gets the text.
    std::string target = path;
    const auto old = sftp.stat(path);
    if (old) {
        const auto real = sftp.real_path(path);
        if (!real) {
            return std::unexpected(real.error());
        }
        target = *real;
        if (!old->is_file()) {
            return std::unexpected(
                SftpError{.code = SftpError::Failure, .message = "Not a regular file"});
        }
    } else if (old.error().code != SftpError::NoSuchFile) {
        return std::unexpected(old.error());
    }
    const auto differs = [&] {
        const auto now = sftp.stat(target);
        return expected && (now ? stamp_from(*now) : FileStamp{}) != *expected;
    };
    if (differs()) {
        changed = true;
        return FileStamp{};
    }
    if (old) { // A new file in its place would also replace one that is read-only.
        const auto writable = sftp.open(target, Sftp::Write);
        if (!writable) {
            return std::unexpected(writable.error());
        }
        std::ignore = sftp.close(*writable);
    }

    // The new content goes beside the file, or if that is not possible, to another place of the
    // host.
    const std::string folder = folder_of(target);
    const std::string name = ".ord-" + random_name();
    std::string copy = joined(folder, name);
    bool beside = true;
    const std::optional<std::uint32_t> mode = old ? std::optional(0600U) : std::nullopt;
    auto handle = sftp.open(copy, Sftp::Write | Sftp::Create | Sftp::New, mode);
    if (!handle && old) {
        beside = false;
        copy = "/tmp/" + name;
        handle = sftp.open(copy, Sftp::Write | Sftp::Create | Sftp::New, mode);
        if (!handle) {
            copy.clear();
        }
    }
    if (!handle && !old) {
        return std::unexpected(handle.error());
    }
    bool keep_copy = false;
    const auto finish = [&](SftpResult<FileStamp> result) {
        if (!copy.empty() && !keep_copy) {
            std::ignore = sftp.remove(copy);
        }
        if (!result && keep_copy) {
            result.error().message += " (the text is in " + copy + ")";
        }
        return result;
    };
    bool same_file = !beside; // must the old file stay, with new content?
    if (handle) {
        SftpResult<void> done = sftp.write(*handle, 0, bytes);
        if (const auto rest = sftp.flush(); done && !rest) {
            done = rest;
        }
        if (done && old && beside) {
            const auto now = sftp.stat_handle(*handle);
            if (now && now->owner != old->owner &&
                !sftp.set(*handle, {.size = {}, .owner = old->owner, .mode = {}, .times = {}})) {
                same_file = true;
            }
            const auto permissions =
                old->mode.transform([](std::uint32_t m) { return m & 07777U; });
            if (!same_file &&
                !sftp.set(*handle, {.size = {}, .owner = {}, .mode = permissions, .times = {}})) {
                same_file = true;
            }
            if (!same_file) { // Another name of the same file would keep the old content.
                const auto lists = sftp.list({folder});
                const std::string own = name_of(target);
                int links = 2; // if the host does not say it
                if (lists && lists->front()) {
                    for (const Sftp::Entry& entry : *lists->front()) {
                        if (entry.name == own) {
                            links = links_of(entry.line).value_or(links);
                        }
                    }
                }
                same_file = links > 1;
            }
        }
        if (done) {
            done = sftp.sync(*handle);
        }
        const auto closed = sftp.close(*handle);
        if (!done || !closed) {
            return finish(std::unexpected(done ? closed.error() : done.error()));
        }
    }
    if (differs()) { // while the text went to the host
        changed = true;
        return finish(FileStamp{});
    }
    SftpResult<void> done;
    if (same_file || (old && !sftp.has("posix-rename@openssh.com"))) {
        done = copy_into(sftp, copy, target, bytes, keep_copy);
    } else {
        done = old ? sftp.replace(copy, target) : sftp.rename(copy, target);
        if (done) {
            copy.clear();
        } else if (!old && sftp.stat(target)) {
            changed = true; // Somebody else made it.
            return finish(FileStamp{});
        }
    }
    if (!done) {
        return finish(std::unexpected(done.error()));
    }
    return finish(sftp.stat(target).transform(stamp_from));
}

RemoteResult<FileStamp> RemoteHost::save(const std::string& path, const Text& text,
                                         TextFormat format,
                                         const std::optional<FileStamp>& expected, bool sudo) {
    std::string bytes;
    const auto encoded = encode_text(text, format, [&](std::string_view part) {
        bytes += part;
        return true;
    });
    if (!encoded) {
        return std::unexpected(
            RemoteError{.kind = Kind::Unencodable, .detail = {}, .offset = encoded.error().offset});
    }
    bool changed = false;
    FileStamp stamp;
    const auto done = with(sudo, [&](Sftp& sftp, std::uint64_t) {
        return resolve(sftp, path)
            .and_then([&](const std::string& real) {
                return write(sftp, real, bytes, expected, changed);
            })
            .transform([&](const FileStamp& now) { stamp = now; });
    });
    if (!done) {
        return std::unexpected(done.error());
    }
    if (changed) {
        return std::unexpected(RemoteError{.kind = Kind::ChangedOnHost, .detail = {}});
    }
    return stamp;
}

// ---------------------------------------------------------------- folders

namespace {

// Folders first, and links as what they lead to. Without what the sidebar never shows.
SftpResult<std::vector<FolderEntry>> entries_of(Sftp& sftp, const std::string& folder,
                                                const std::vector<Sftp::Entry>& found) {
    std::vector<FolderEntry> entries;
    std::vector<std::string> links;
    for (const Sftp::Entry& each : found) {
        if (is_hidden_from_people(each.name)) {
            continue;
        }
        entries.push_back({.name = each.name,
                           .folder = each.attributes.is_folder(),
                           .link = each.attributes.is_link()});
        if (entries.back().link) {
            links.push_back(joined(folder, each.name));
        }
    }
    const auto targets = sftp.stat_all(links);
    if (!targets) {
        return std::unexpected(targets.error());
    }
    std::size_t next = 0;
    for (FolderEntry& entry : entries) {
        if (entry.link) {
            const auto& target = (*targets)[next++];
            entry.folder = target && target->is_folder();
        }
    }
    sort_for_people(entries);
    return entries;
}

} // namespace

RemoteResult<std::vector<FolderEntry>> RemoteHost::list(const std::string& folder) {
    std::vector<FolderEntry> entries;
    const auto done = with(false, [&](Sftp& sftp, std::uint64_t) -> SftpResult<void> {
        const auto lists = sftp.list({folder});
        if (!lists) {
            return std::unexpected(lists.error());
        }
        if (!lists->front()) {
            return std::unexpected(lists->front().error());
        }
        return entries_of(sftp, folder, *lists->front()).transform([&](auto all) {
            entries = std::move(all);
        });
    });
    return done.transform([&] { return std::move(entries); });
}

RemoteResult<FolderIndex> RemoteHost::index(const std::string& folder, std::size_t limit,
                                            const std::stop_token& stop) {
    FolderIndex index;
    std::map<std::string, std::vector<FolderEntry>> known; // of each folder, by its path from here
    std::vector<std::string> next{""};
    std::size_t files = 0;
    while (!next.empty() && !stop.stop_requested() && files <= limit) {
        const std::size_t count = std::min(next.size(), together);
        const std::vector<std::string> now(next.begin(),
                                           next.begin() + static_cast<std::ptrdiff_t>(count));
        next.erase(next.begin(), next.begin() + static_cast<std::ptrdiff_t>(count));
        // Each step lets other work on this host go on in between.
        const auto done = with(false, [&](Sftp& sftp, std::uint64_t) -> SftpResult<void> {
            std::vector<std::string> paths;
            paths.reserve(now.size());
            for (const std::string& each : now) {
                paths.push_back(each.empty() ? folder : joined(folder, each));
            }
            const auto lists = sftp.list(paths);
            if (!lists) {
                return std::unexpected(lists.error());
            }
            for (std::size_t i = 0; i < count; ++i) {
                if (!(*lists)[i]) {
                    continue; // not for this user
                }
                std::vector<FolderEntry>& entries = known[now[i]];
                for (const Sftp::Entry& each : *(*lists)[i]) {
                    const bool is_folder = each.attributes.is_folder();
                    if (is_hidden_from_people(each.name)) {
                        continue;
                    }
                    entries.push_back({.name = each.name, .folder = is_folder, .link = false});
                    if (is_folder && !holds_work_of_tools(each.name)) {
                        next.push_back(now[i].empty() ? each.name : now[i] + "/" + each.name);
                    } else if (!is_folder) {
                        ++files;
                    }
                }
                sort_for_people(entries);
            }
            return {};
        });
        if (!done) {
            return std::unexpected(done.error());
        }
    }
    index.more = files > limit || !next.empty();
    std::size_t added = 0;
    const auto add = [&](const auto& self, const std::string& path) -> void {
        const auto found = known.find(path);
        if (found == known.end()) {
            return;
        }
        for (const FolderEntry& entry : found->second) {
            if (!entry.folder && added++ >= limit) {
                return;
            }
            std::string own = path.empty() ? entry.name : path + "/" + entry.name;
            index.entries.push_back({.path = own, .folder = entry.folder});
            if (entry.folder) {
                self(self, own);
            }
        }
    };
    add(add, "");
    return index;
}

RemoteResult<void> RemoteHost::create(const std::string& file) {
    return with(false, [&](Sftp& sftp, std::uint64_t) -> SftpResult<void> {
        const auto handle = sftp.open(file, Sftp::Write | Sftp::Create | Sftp::New);
        if (!handle) {
            return std::unexpected(handle.error());
        }
        return sftp.close(*handle);
    });
}

RemoteResult<void> RemoteHost::rename(const std::string& from, const std::string& to) {
    return with(false, [&](Sftp& sftp, std::uint64_t) { return sftp.rename(from, to); });
}

// ---------------------------------------------------------------- tail

RemoteTail::~RemoteTail() {
    if (copy_ >= 0) {
        ::close(copy_);
    }
}

// Opens the file, and goes to where the copy ends if it is still the same file.
SftpResult<void> RemoteTail::find_place(Sftp& sftp) {
    const auto handle = sftp.open(path_, Sftp::Read);
    if (!handle) {
        return std::unexpected(handle.error());
    }
    handle_ = *handle;
    const auto now = sftp.stat_handle(handle_);
    if (!now) {
        return std::unexpected(now.error());
    }
    size_ = now->size.value_or(0);
    if (!started_) {
        started_ = true;
        offset_ = whole_ || size_ <= shown ? 0 : size_ - shown;
        cut_ = offset_ > 0;
        in_first_line_ = cut_;
        return {};
    }
    std::string before;
    if (offset_ >= last_.size() && size_ >= offset_ && !last_.empty()) {
        const auto read =
            sftp.read(handle_, offset_ - last_.size(), last_.size(), [&](std::string_view bytes) {
                before += bytes;
                return true;
            });
        if (!read) {
            return read;
        }
    }
    if (before != last_ || size_ < offset_) {
        offset_ = 0; // a new file
    }
    return {};
}

SftpResult<void> RemoteTail::pull(Sftp& sftp, std::chrono::steady_clock::time_point end) {
    return sftp.read(handle_, offset_, UINT64_MAX, [&](std::string_view bytes) {
        offset_ += bytes.size();
        last_ = (last_ + std::string(bytes))
                    .substr(std::max<std::size_t>(last_.size() + bytes.size(), 1024) - 1024);
        if (in_first_line_) {
            const std::size_t line = bytes.find('\n');
            bytes.remove_prefix(line == std::string_view::npos ? bytes.size() : line + 1);
            begin_ = offset_ - bytes.size();
            in_first_line_ = line == std::string_view::npos;
        }
        while (!bytes.empty()) {
            const ssize_t written = ::write(copy_, bytes.data(), bytes.size());
            if (written < 0 && errno == EINTR) {
                continue;
            }
            if (written < 0) {
                write_error_ = errno;
                return false;
            }
            copied_ += static_cast<std::uint64_t>(written);
            bytes.remove_prefix(static_cast<std::size_t>(written));
        }
        return std::chrono::steady_clock::now() < end;
    });
}

RemoteResult<RemoteTail::State> RemoteTail::step(RemoteHost& host, std::chrono::milliseconds time) {
    const auto end = std::chrono::steady_clock::now() + time;
    State state;
    const auto done =
        host.with(sudo_, [&](Sftp& sftp, std::uint64_t connection) -> SftpResult<void> {
            if (connection_ != connection || handle_.empty()) {
                if (const auto found = find_place(sftp); !found) {
                    handle_.clear();
                    return found;
                }
                connection_ = connection;
            }
            if (const auto pulled = pull(sftp, end); !pulled) {
                return pulled;
            }
            const auto named = sftp.stat(path_);
            const auto own = sftp.stat_handle(handle_);
            if (!own) {
                return std::unexpected(own.error());
            }
            size_ = own->size.value_or(0);
            if (size_ < offset_) { // emptied, as some programs do with their log
                offset_ = 0;
                last_.clear();
            } else if (named && size_ == offset_) {
                // The own file was asked later, so it is at least as long, if it is the same one.
                // If it is longer, a second look decides.
                const auto shorter = [&](const SftpAttributes& one) {
                    return one.size.value_or(0) != size_ || one.times != own->times;
                };
                if (shorter(*named)) {
                    const auto again = sftp.stat(path_);
                    const auto own_again = sftp.stat_handle(handle_);
                    if (again && own_again && own_again->size == own->size &&
                        own_again->times == own->times && shorter(*again)) {
                        std::ignore = sftp.close(handle_);
                        handle_.clear(); // Another file has the name now.
                        offset_ = 0;
                        last_.clear();
                        const auto next = sftp.open(path_, Sftp::Read);
                        if (!next) {
                            return {}; // not there yet
                        }
                        handle_ = *next;
                        size_ = again->size.value_or(0);
                    }
                }
            }
            state = {.size = size_,
                     .missing = size_ - std::min(size_, offset_),
                     .cut = cut_,
                     .begin = begin_};
            return {};
        });
    if (!done) {
        return std::unexpected(done.error());
    }
    if (write_error_ != 0) {
        return std::unexpected(
            RemoteError{.kind = Kind::Failed,
                        .detail = std::generic_category().message(std::exchange(write_error_, 0))});
    }
    return state;
}

} // namespace ord
