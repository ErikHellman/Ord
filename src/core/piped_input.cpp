// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/piped_input.h"

#include "core/large_text.h"
#include "core/recovery.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <limits>
#include <poll.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace ord {
namespace {

using Clock = std::chrono::steady_clock;

constexpr std::size_t part_size = 65'536;
constexpr int look_ms = 1000; // for the end of the reader
constexpr std::chrono::minutes unused_age{1};

bool write_all(int to, const char* data, std::size_t size) {
    while (size > 0) {
        const ssize_t written = ::write(to, data, size);
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            return false;
        }
        data += written;
        size -= static_cast<std::size_t>(written);
    }
    return true;
}

// Runs in a process of its own, which was made by fork(), so it only uses system calls.
void pump(int from, int to) {
    std::array<char, part_size> part{};
    for (;;) {
        pollfd wait{.fd = from, .events = POLLIN, .revents = 0};
        const int ready = ::poll(&wait, 1, look_ms);
        struct stat info{};
        if (::fstat(to, &info) != 0 || info.st_nlink == 0) {
            return; // nobody shows it any more
        }
        if (ready <= 0) {
            continue;
        }
        const ssize_t size = ::read(from, part.data(), part.size());
        if (size < 0 && errno == EINTR) {
            continue;
        }
        if (size <= 0 || !write_all(to, part.data(), static_cast<std::size_t>(size))) {
            break;
        }
    }
    ::fchmod(to, S_IRUSR); // tells the viewer that this was all
}

void start_pump(int from, int to) {
    const pid_t child = ::fork();
    if (child == 0) {
        // Once more, so that nobody has to wait for it.
        if (::fork() == 0) {
            // Ctrl+C in the terminal ends the other program, and its last lines still come.
            ::signal(SIGINT, SIG_IGN); // NOLINT(performance-no-int-to-ptr)
            ::signal(SIGHUP, SIG_IGN); // NOLINT(performance-no-int-to-ptr)
            const int nothing = ::open("/dev/null", O_RDWR | O_CLOEXEC); // NOLINT(*-vararg)
            for (const int stream : {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO}) {
                if (stream != from && stream != to) {
                    ::dup2(nothing, stream);
                }
            }
            // The rest could keep pipes and windows of others open.
            const auto [low, high] = std::minmax(from, to);
            for (const auto& [first, last] :
                 {std::pair(STDERR_FILENO + 1, low - 1), std::pair(low + 1, high - 1),
                  std::pair(high + 1, std::numeric_limits<int>::max())}) {
                if (first <= last && first > STDERR_FILENO) {
                    ::close_range(static_cast<unsigned>(first), static_cast<unsigned>(last), 0);
                }
            }
            pump(from, to);
        }
        ::_exit(0);
    }
    if (child > 0) {
        while (::waitpid(child, nullptr, 0) < 0 && errno == EINTR) {
        }
    }
}

} // namespace

PipedInput read_piped_input(int from, std::chrono::milliseconds patience) {
    PipedInput input;
    const auto end = Clock::now() + patience;
    std::array<char, part_size> part{};
    for (;;) {
        const auto left = std::chrono::ceil<std::chrono::milliseconds>(end - Clock::now());
        pollfd wait{.fd = from, .events = POLLIN, .revents = 0};
        const int ready = left.count() > 0 ? ::poll(&wait, 1, static_cast<int>(left.count())) : 0;
        if (ready < 0 && errno == EINTR) {
            continue;
        }
        if (ready > 0) {
            const ssize_t size = ::read(from, part.data(), part.size());
            if (size > 0) {
                input.text.append(part.data(), static_cast<std::size_t>(size));
                if (input.text.size() < large_file_size) {
                    continue;
                }
            } else if (size == 0 || errno != EINTR) {
                return input;
            } else {
                continue;
            }
        }
        break;
    }
    const auto file = make_stream_file();
    if (!file) { // then all of it must fit into the memory
        for (;;) {
            const ssize_t size = ::read(from, part.data(), part.size());
            if (size > 0) {
                input.text.append(part.data(), static_cast<std::size_t>(size));
            } else if (size == 0 || errno != EINTR) {
                return input;
            }
        }
    }
    write_all(file->second, input.text.data(), input.text.size());
    start_pump(from, file->second);
    ::close(file->second);
    if (const int nothing = ::open("/dev/null", O_RDONLY | O_CLOEXEC); nothing >= 0) { // NOLINT
        ::dup2(nothing, from);
        ::close(nothing);
    }
    return {.text = {}, .stream = file->first};
}

std::filesystem::path stream_folder() {
    return RecoveryStore::default_folder().parent_path() / "streams";
}

bool is_stream_file(const std::filesystem::path& file) {
    struct stat info{};
    return file.lexically_normal().parent_path() == stream_folder() &&
           ::lstat(file.c_str(), &info) == 0 && S_ISREG(info.st_mode);
}

std::expected<std::pair<std::filesystem::path, int>, std::error_code> make_stream_file() {
    const std::filesystem::path folder = stream_folder();
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    if (!error) {
        std::filesystem::permissions(folder, std::filesystem::perms::owner_all, error);
    }
    if (error) {
        return std::unexpected(error);
    }
    for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
        const auto changed = entry.last_write_time(error);
        if (error || std::filesystem::file_time_type::clock::now() - changed < unused_age) {
            continue;
        }
        if (const int old = use_stream_file(entry.path()); old >= 0) {
            if (::flock(old, LOCK_EX | LOCK_NB) == 0) {
                ::unlink(entry.path().c_str());
            }
            ::close(old);
        }
    }
    std::string name = (folder / "output-XXXXXX").string();
    const int descriptor = ::mkostemp(name.data(), O_CLOEXEC | O_APPEND);
    if (descriptor < 0) {
        return std::unexpected(std::error_code(errno, std::system_category()));
    }
    ::flock(descriptor, LOCK_SH);
    return std::pair(std::filesystem::path(name), descriptor);
}

int use_stream_file(const std::filesystem::path& file) {
    const int descriptor = ::open(file.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW); // NOLINT
    if (descriptor >= 0) {
        ::flock(descriptor, LOCK_SH | LOCK_NB);
    }
    return descriptor;
}

} // namespace ord
