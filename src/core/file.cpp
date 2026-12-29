// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/file.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ord {
namespace {

class Descriptor {
public:
    explicit Descriptor(int fd) : fd_(fd) {}
    ~Descriptor() {
        if (fd_ >= 0) {
            ::close(fd_);
        }
    }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    int get() const { return fd_; }

private:
    int fd_;
};

std::unexpected<std::error_code> last_error() {
    return std::unexpected(std::error_code(errno, std::generic_category()));
}

} // namespace

std::expected<Text, std::error_code> load_file(const std::filesystem::path& path) {
    const Descriptor file(::open(path.c_str(), O_RDONLY | O_CLOEXEC));
    if (file.get() < 0) {
        return last_error();
    }
    struct stat info{};
    if (::fstat(file.get(), &info) != 0) {
        return last_error();
    }
    if (S_ISDIR(info.st_mode)) {
        return std::unexpected(std::make_error_code(std::errc::is_a_directory));
    }

    // One byte more than expected, so that a correct size needs no second buffer.
    std::size_t capacity = static_cast<std::size_t>(info.st_size) + 1;
    std::shared_ptr<char[]> data = std::make_shared_for_overwrite<char[]>(capacity);
    std::size_t used = 0;
    while (true) {
        if (used == capacity) { // the file grew, or has no size, as in /proc
            const std::size_t larger = (capacity * 2) + 4096;
            std::shared_ptr<char[]> copy = std::make_shared_for_overwrite<char[]>(larger);
            std::memcpy(copy.get(), data.get(), used);
            data = std::move(copy);
            capacity = larger;
        }
        const ssize_t got = ::read(file.get(), data.get() + used, capacity - used);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got < 0) {
            return last_error();
        }
        if (got == 0) {
            break;
        }
        used += static_cast<std::size_t>(got);
    }
    return Text::adopt(std::shared_ptr<const char>(data, data.get()), used);
}

} // namespace ord
