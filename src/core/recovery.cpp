// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/recovery.h"

#include "core/text_buffer.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <fcntl.h>
#include <string_view>
#include <sys/file.h>
#include <unistd.h>

namespace ord {
namespace {

// The format: this line, then "name value" lines, an empty line and the text as UTF-8.
constexpr std::string_view signature = "Ord recovery copy 1\n";
constexpr std::string_view extension = ".copy";
constexpr std::string_view lock_extension = ".lock";
constexpr std::size_t longest_header = std::size_t{64} * 1024;

// A path can have any byte but zero, also a line break.
std::string escape(std::string_view value) {
    std::string out;
    for (const char c : value) {
        if (c == '\\') {
            out += "\\\\";
        } else if (c == '\n') {
            out += "\\n";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::string unescape(std::string_view value) {
    std::string out;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\' && i + 1 < value.size()) {
            ++i;
            out.push_back(value[i] == 'n' ? '\n' : value[i]);
        } else {
            out.push_back(value[i]);
        }
    }
    return out;
}

std::string random_name() {
    std::array<unsigned char, 12> random{};
    if (::getentropy(random.data(), random.size()) != 0) {
        std::abort(); // cannot fail for so few bytes
    }
    std::string name;
    for (const unsigned char byte : random) {
        name.push_back(static_cast<char>('a' + (byte % 26)));
    }
    return name;
}

std::error_code make_folder(const std::filesystem::path& folder) {
    std::error_code error;
    if (std::filesystem::create_directories(folder, error)) {
        std::filesystem::permissions(folder, std::filesystem::perms::owner_all, error);
    }
    return error;
}

bool is_locked(const std::filesystem::path& lock) {
    const int fd = ::open(lock.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    const bool locked = ::flock(fd, LOCK_EX | LOCK_NB) != 0;
    ::close(fd);
    return locked;
}

template <typename Number>
Number number(std::string_view value) {
    Number result{};
    std::from_chars(value.data(), value.data() + value.size(), result);
    return result;
}

template <typename Enum>
Enum choice(std::string_view value, Enum last) {
    const auto index = number<unsigned>(value);
    return index <= static_cast<unsigned>(last) ? static_cast<Enum>(index) : Enum{};
}

} // namespace

std::filesystem::path RecoveryStore::default_folder() {
    // Relative paths in this variable are not valid, says the XDG specification.
    // NOLINTBEGIN(concurrency-mt-unsafe): nothing in Ord changes the environment
    if (const char* state = std::getenv("XDG_STATE_HOME"); state != nullptr && *state == '/') {
        return std::filesystem::path(state) / "ord" / "recovery";
    }
    const char* home = std::getenv("HOME");
    // NOLINTEND(concurrency-mt-unsafe)
    return std::filesystem::path(home != nullptr ? home : "/tmp") / ".local/state/ord/recovery";
}

// The lock ends with the process, also after a crash.
struct RecoveryStore::Session {
    std::string name;
    std::filesystem::path lock;
    int fd = -1;

    Session() = default;
    ~Session() {
        if (fd >= 0) {
            std::error_code ignored;
            std::filesystem::remove(lock, ignored);
            ::close(fd);
        }
    }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
};

RecoveryStore::RecoveryStore(std::filesystem::path folder)
    : folder_(std::move(folder)), session_(std::make_shared<Session>()) {}

std::string RecoveryStore::new_id() const {
    if (session_->name.empty()) {
        session_->name = random_name();
        session_->lock = folder_ / (session_->name + std::string(lock_extension));
        std::ignore = make_folder(folder_);
        session_->fd = ::open(session_->lock.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (session_->fd >= 0) {
            ::flock(session_->fd, LOCK_EX | LOCK_NB);
        }
    }
    return session_->name + '-' + random_name();
}

std::filesystem::path RecoveryStore::path_of(const std::string& id) const {
    return folder_ / (id + std::string(extension));
}

std::expected<void, std::error_code> RecoveryStore::write(const std::string& id,
                                                          const RecoveryCopy& copy) const {
    if (const std::error_code error = make_folder(folder_)) {
        return std::unexpected(error);
    }
    std::string header(signature);
    const auto line = [&](std::string_view name, const std::string& value) {
        header.append(name).append(" ").append(value).append("\n");
    };
    line("file", escape(copy.file.native()));
    line("title", escape(copy.title));
    line("encoding", std::to_string(static_cast<int>(copy.format.encoding)));
    line("line-ending", std::to_string(static_cast<int>(copy.format.line_ending)));
    line("bom", copy.format.bom ? "1" : "0");
    line("device", std::to_string(copy.stamp.device));
    line("inode", std::to_string(copy.stamp.inode));
    line("size", std::to_string(copy.stamp.size));
    line("modified-s", std::to_string(copy.stamp.modified_s));
    line("modified-ns", std::to_string(copy.stamp.modified_ns));
    line("caret", std::to_string(copy.caret));
    line("bytes", copy.is_bytes ? "1" : "0");
    line("length", std::to_string(copy.text.size()));
    header.append("\n");

    TextBuffer whole(copy.text); // shares the text
    whole.insert(0, header);
    if (const auto saved = save_file(path_of(id), whole.text(), {}); !saved) {
        return std::unexpected(saved.error().code);
    }
    return {};
}

void RecoveryStore::remove(const std::string& id) const {
    std::error_code ignored;
    std::filesystem::remove(path_of(id), ignored);
}

std::vector<std::string> RecoveryStore::ids() const {
    std::vector<std::pair<std::filesystem::file_time_type, std::string>> found;
    std::error_code error;
    for (std::filesystem::directory_iterator entry(folder_, error), end; !error && entry != end;
         entry.increment(error)) {
        std::error_code ignored;
        if (entry->path().extension() == extension && entry->is_regular_file(ignored)) {
            found.emplace_back(entry->last_write_time(ignored), entry->path().stem().string());
        }
    }
    std::ranges::sort(found);
    std::vector<std::string> ids;
    ids.reserve(found.size());
    for (auto& [time, id] : found) {
        ids.push_back(std::move(id));
    }
    return ids;
}

std::vector<std::string> RecoveryStore::abandoned() const {
    std::vector<std::string> found = ids();
    std::erase_if(found, [this](const std::string& id) {
        const std::string session = id.substr(0, id.find('-'));
        return session == session_->name ||
               is_locked(folder_ / (session + std::string(lock_extension)));
    });
    // What a crash leaves
    std::error_code error;
    for (std::filesystem::directory_iterator entry(folder_, error), end; !error && entry != end;
         entry.increment(error)) {
        if (entry->path().extension() == lock_extension && !is_locked(entry->path())) {
            std::error_code ignored;
            std::filesystem::remove(entry->path(), ignored);
        }
    }
    return found;
}

std::optional<std::string> RecoveryStore::adopt(const std::string& id) const {
    std::string own = new_id();
    std::error_code error;
    std::filesystem::rename(path_of(id), path_of(own), error);
    return error ? std::nullopt : std::optional(std::move(own));
}

std::optional<RecoveryCopy> RecoveryStore::read(const std::string& id) const {
    const auto loaded = load_bytes(path_of(id));
    if (!loaded) {
        return std::nullopt;
    }
    const std::string start = loaded->substr(0, longest_header);
    const std::size_t header_end = start.find("\n\n");
    if (!start.starts_with(signature) || header_end == std::string::npos) {
        return std::nullopt;
    }
    RecoveryCopy copy;
    std::size_t length = 0;
    std::string_view rest = std::string_view(start).substr(0, header_end + 1);
    rest.remove_prefix(signature.size());
    while (!rest.empty()) {
        const std::string_view line = rest.substr(0, rest.find('\n'));
        rest.remove_prefix(line.size() + 1);
        const std::size_t space = std::min(line.find(' '), line.size());
        const std::string_view name = line.substr(0, space);
        const std::string_view value = line.substr(std::min(space + 1, line.size()));
        if (name == "file") {
            copy.file = unescape(value);
        } else if (name == "title") {
            copy.title = unescape(value);
        } else if (name == "encoding") {
            copy.format.encoding = choice(value, Encoding::Windows1252);
        } else if (name == "line-ending") {
            copy.format.line_ending = choice(value, LineEnding::Cr);
        } else if (name == "bom") {
            copy.format.bom = value == "1";
        } else if (name == "bytes") {
            copy.is_bytes = value == "1";
        } else if (name == "device") {
            copy.stamp.device = number<std::uint64_t>(value);
        } else if (name == "inode") {
            copy.stamp.inode = number<std::uint64_t>(value);
        } else if (name == "size") {
            copy.stamp.size = number<std::uint64_t>(value);
        } else if (name == "modified-s") {
            copy.stamp.modified_s = number<std::int64_t>(value);
        } else if (name == "modified-ns") {
            copy.stamp.modified_ns = number<std::int64_t>(value);
        } else if (name == "caret") {
            copy.caret = number<std::size_t>(value);
        } else if (name == "length") {
            length = number<std::size_t>(value);
        }
    }
    TextBuffer whole(*loaded);
    whole.erase(0, header_end + 2);
    if (whole.text().size() != length) {
        return std::nullopt; // not complete
    }
    copy.text = whole.text();
    copy.caret = std::min(copy.caret, length);
    return copy;
}

} // namespace ord
