// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "instance.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>

namespace ord {
namespace {

using namespace std::chrono_literals;

constexpr char opened_answer = 'o';
constexpr char closed_answer = 'c';
constexpr int waiting_commands = 16;
constexpr std::size_t read_size = 65'536;
constexpr int answer_timeout_s = 10;

std::optional<sockaddr_un> address_of(const std::filesystem::path& path) {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.empty() || path.native().size() >= sizeof(address.sun_path)) {
        return std::nullopt;
    }
    std::memcpy(address.sun_path, path.c_str(), path.native().size() + 1);
    return address;
}

const sockaddr* generic(const sockaddr_un& address) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): this is how sockets work
    return reinterpret_cast<const sockaddr*>(&address);
}

bool same_user(int connection) {
    ucred other{};
    socklen_t size = sizeof(other);
    return ::getsockopt(connection, SOL_SOCKET, SO_PEERCRED, &other, &size) == 0 &&
           other.uid == ::getuid();
}

bool send_all(int connection, std::string_view bytes) {
    while (!bytes.empty()) {
        const ssize_t sent = ::send(connection, bytes.data(), bytes.size(), MSG_NOSIGNAL);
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

void answer(int connection, char what) {
    std::ignore = ::send(connection, &what, 1, MSG_NOSIGNAL | MSG_DONTWAIT);
}

} // namespace

Caller::~Caller() {
    if (!stopped_) {
        answer(connection_.get(), closed_answer);
    }
}

void Caller::opened() const {
    answer(connection_.get(), opened_answer);
}

std::optional<int> wait_for_answer(int connection, bool until_closed) {
    bool opened = false;
    for (;;) {
        char what = 0;
        const ssize_t size = ::recv(connection, &what, 1, 0);
        if (size < 0 && errno == EINTR) {
            continue;
        }
        if (size <= 0) {
            return opened ? std::optional(EXIT_FAILURE) : std::nullopt;
        }
        opened = true;
        if (what == closed_answer || !until_closed) {
            return EXIT_SUCCESS;
        }
        // The user can take as long as they want.
        const timeval no_limit{};
        ::setsockopt(connection, SOL_SOCKET, SO_RCVTIMEO, &no_limit, sizeof(no_limit));
    }
}

std::filesystem::path Instance::default_socket() {
    // NOLINTBEGIN(concurrency-mt-unsafe): called before there are threads
    const char* folder = std::getenv("XDG_RUNTIME_DIR");
    const char* display = std::getenv("WAYLAND_DISPLAY");
    display = display != nullptr && *display != '\0' ? display : std::getenv("DISPLAY");
    // NOLINTEND(concurrency-mt-unsafe)
    if (folder == nullptr || *folder != '/' || display == nullptr) {
        return {};
    }
    std::string name = "ord-";
    for (const char* c = display; *c != '\0'; ++c) {
        name += *c == '/' ? '_' : *c;
    }
    return std::filesystem::path(folder) / name;
}

std::optional<int> Instance::forward(const std::filesystem::path& socket,
                                     const OpenRequest& request) {
    const auto address = address_of(socket);
    if (!address) {
        return std::nullopt;
    }
    const Descriptor connection(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!connection || ::connect(connection.get(), generic(*address), sizeof(*address)) != 0 ||
        !same_user(connection.get())) {
        return std::nullopt;
    }
    // A program that hangs does not hold up the command.
    const timeval timeout{.tv_sec = answer_timeout_s, .tv_usec = 0};
    for (const int option : {SO_RCVTIMEO, SO_SNDTIMEO}) {
        ::setsockopt(connection.get(), SOL_SOCKET, option, &timeout, sizeof(timeout));
    }
    if (!send_all(connection.get(), request.encode())) {
        return std::nullopt;
    }
    ::shutdown(connection.get(), SHUT_WR);
    return wait_for_answer(connection.get(), request.wait);
}

std::unique_ptr<Instance> Instance::claim(const std::filesystem::path& socket) {
    const auto address = address_of(socket);
    if (!address) {
        return nullptr;
    }
    std::filesystem::path lock_file = socket;
    lock_file += ".lock";
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
    Descriptor lock(
        ::open(lock_file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, S_IRUSR | S_IWUSR));
    if (!lock || ::flock(lock.get(), LOCK_EX | LOCK_NB) != 0) {
        return nullptr;
    }
    // The lock is ours, so a socket that is there is left from a crash.
    ::unlink(socket.c_str());
    Descriptor listener(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    if (!listener || ::bind(listener.get(), generic(*address), sizeof(*address)) != 0 ||
        ::listen(listener.get(), waiting_commands) != 0) {
        return nullptr;
    }
    return std::unique_ptr<Instance>(new Instance(socket, std::move(lock), std::move(listener)));
}

Instance::~Instance() {
    if (owner_) {
        ::unlink(socket_.c_str());
    }
}

void Instance::listen(Open open) {
    open_ = std::move(open);
    notifier_ = std::make_unique<QSocketNotifier>(listener_.get(), QSocketNotifier::Read);
    QObject::connect(notifier_.get(), &QSocketNotifier::activated, &connections_,
                     [this] { accept(); });
}

void Instance::accept() {
    Descriptor connection(
        ::accept4(listener_.get(), nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK));
    if (!connection || !same_user(connection.get())) {
        return;
    }
    auto* notifier = new QSocketNotifier(connection.get(), QSocketNotifier::Read, &connections_);
    QObject::connect(notifier, &QSocketNotifier::activated, &connections_,
                     [this, notifier, bytes = std::string(),
                      held = std::make_shared<Descriptor>(std::move(connection))] mutable {
                         for (;;) {
                             std::array<char, read_size> part{};
                             const ssize_t size = ::recv(held->get(), part.data(), part.size(), 0);
                             if (size > 0) {
                                 bytes.append(part.data(), static_cast<std::size_t>(size));
                                 continue;
                             }
                             if (size < 0 && (errno == EAGAIN || errno == EINTR)) {
                                 return;
                             }
                             break;
                         }
                         notifier->setEnabled(false);
                         notifier->deleteLater();
                         if (const auto request = OpenRequest::decode(bytes)) {
                             const auto caller = std::make_shared<Caller>(std::move(*held));
                             open_(*request, caller);
                             caller->opened();
                         }
                     });
}

} // namespace ord
