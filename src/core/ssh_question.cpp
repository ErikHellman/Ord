// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/ssh_question.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

namespace ord {
namespace {

constexpr std::size_t longest = 64UZ * 1024;
constexpr int step_ms = 100;

std::string_view between(std::string_view text, std::string_view before, std::string_view after) {
    const std::size_t from = text.find(before);
    if (from == std::string_view::npos) {
        return {};
    }
    const std::string_view rest = text.substr(from + before.size());
    const std::size_t to = rest.find(after);
    return to == std::string_view::npos ? std::string_view() : rest.substr(0, to);
}

bool address_of(const std::string& path, sockaddr_un& address) {
    address = {};
    address.sun_family = AF_UNIX;
    if (path.size() >= sizeof(address.sun_path)) {
        return false;
    }
    std::ranges::copy(path, std::begin(address.sun_path));
    return true;
}

bool send_all(int socket, std::string_view bytes) {
    while (!bytes.empty()) {
        const ssize_t sent = ::send(socket, bytes.data(), bytes.size(), MSG_NOSIGNAL);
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

// Until the other side stops writing
std::string receive_all(int socket) {
    std::string bytes;
    std::array<char, 4096> part{};
    while (bytes.size() < longest) {
        const ssize_t got = ::recv(socket, part.data(), part.size(), 0);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got <= 0) {
            break;
        }
        bytes.append(part.data(), static_cast<std::size_t>(got));
    }
    return bytes;
}

bool hung_up(int socket) {
    pollfd state{.fd = socket, .events = 0, .revents = 0};
    return ::poll(&state, 1, 0) > 0 &&
           (static_cast<unsigned>(state.revents) & unsigned{POLLHUP | POLLERR}) != 0;
}

} // namespace

SshQuestion read_ssh_question(std::string_view prompt, std::string_view hint) {
    using Kind = SshQuestion::Kind;
    SshQuestion question;
    std::string_view text = prompt;
    while (text.ends_with(' ') || text.ends_with('\n') || text.ends_with(':')) {
        text.remove_suffix(1);
    }
    question.text = text;
    std::string lower(prompt);
    std::ranges::transform(lower, lower.begin(), [](char each) {
        return each >= 'A' && each <= 'Z' ? static_cast<char>(each + ('a' - 'A')) : each;
    });
    if (hint == "none") {
        question.kind = Kind::Notice;
    } else if (lower.contains("authenticity of host")) {
        question.kind = Kind::NewHost;
        question.subject = between(prompt, "authenticity of host '", "'");
        const std::size_t at = prompt.find("SHA256:");
        const std::size_t from = at != std::string_view::npos ? at : prompt.find("MD5:");
        if (from != std::string_view::npos) {
            std::string_view print = prompt.substr(from);
            print = print.substr(0, print.find_first_of(" \r\n"));
            while (print.ends_with('.')) {
                print.remove_suffix(1);
            }
            question.fingerprint = print;
        }
        const std::size_t name = prompt.find(" key fingerprint is");
        if (name != std::string_view::npos) {
            const std::string_view line = prompt.substr(0, name);
            question.key_type = line.substr(line.find_last_of(" \n") + 1);
        }
    } else if (hint == "confirm" || lower.contains("(yes/no")) {
        question.kind = Kind::Confirm;
    } else if (lower.starts_with("enter passphrase for")) {
        question.kind = Kind::Passphrase;
        question.subject = between(prompt, "'", "'");
    } else if (lower.starts_with("enter pin for")) {
        question.kind = Kind::Code; // Too many wrong ones block a card, so none is kept.
    } else if (lower.ends_with("'s password: ") || lower.ends_with("'s password:")) {
        question.kind = Kind::Password;
        question.subject = prompt.substr(0, lower.rfind("'s password"));
    } else if (prompt.starts_with('(') && lower.contains(") password") &&
               !lower.contains("one-time") && !lower.contains("one time")) {
        // "(me@host) Password: " of a host that asks through PAM
        question.kind = Kind::Password;
        question.subject = between(prompt, "(", ")");
    }
    return question;
}

SshAskServer::SshAskServer(const std::filesystem::path& socket, Answer answer)
    : answer_(std::move(answer)) {
    sockaddr_un address{};
    if (!address_of(socket.string(), address)) {
        return;
    }
    listener_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (listener_ < 0) {
        return;
    }
    // NOLINTNEXTLINE(*-reinterpret-cast)
    if (::bind(listener_, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0 ||
        ::listen(listener_, 4) != 0) {
        ::close(listener_);
        listener_ = -1;
        return;
    }
    thread_ = std::jthread([this](const std::stop_token& stop) { serve(stop); });
}

SshAskServer::~SshAskServer() {
    if (thread_.joinable()) {
        thread_.request_stop();
        thread_.join();
    }
    if (listener_ >= 0) {
        ::close(listener_);
    }
}

void SshAskServer::serve(const std::stop_token& stop) const {
    while (!stop.stop_requested()) {
        pollfd ready{.fd = listener_, .events = POLLIN, .revents = 0};
        if (::poll(&ready, 1, step_ms) <= 0) {
            continue;
        }
        const int client = ::accept4(listener_, nullptr, nullptr, SOCK_CLOEXEC);
        if (client < 0) {
            continue;
        }
        timeval limit{.tv_sec = 2, .tv_usec = 0};
        ::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
        ucred who{};
        socklen_t size = sizeof(who);
        const bool mine = ::getsockopt(client, SOL_SOCKET, SO_PEERCRED, &who, &size) == 0 &&
                          who.uid == ::getuid();
        const std::string message = mine ? receive_all(client) : std::string();
        if (const std::size_t end = message.find('\0'); end != std::string::npos) {
            const SshQuestion question =
                read_ssh_question(std::string_view(message).substr(end + 1),
                                  std::string_view(message).substr(0, end));
            const auto answer =
                answer_(question, [&] { return stop.stop_requested() || hung_up(client); });
            if (answer) {
                send_all(client, "1" + *answer);
            }
        }
        ::close(client);
    }
}

int ask_through_socket(const char* socket, std::string_view prompt, std::string_view hint) {
    sockaddr_un address{};
    if (socket == nullptr || !address_of(socket, address)) {
        return 1;
    }
    const int server = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    std::string question(hint);
    question += '\0';
    question += prompt;
    // NOLINTNEXTLINE(*-reinterpret-cast)
    if (::connect(server, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0 ||
        !send_all(server, question) || ::shutdown(server, SHUT_WR) != 0) {
        return 1;
    }
    const std::string answer = receive_all(server);
    if (!answer.starts_with('1')) {
        return 1;
    }
    const std::string line = answer.substr(1) + "\n";
    return ::write(STDOUT_FILENO, line.data(), line.size()) == static_cast<ssize_t>(line.size())
               ? 0
               : 1;
}

} // namespace ord
