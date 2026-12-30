// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/file.h"

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <vector>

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

std::unexpected<SaveError> system_error(int code) {
    return std::unexpected(SaveError{.kind = SaveError::Kind::System,
                                     .code = std::error_code(code, std::generic_category())});
}

FileStamp stamp_from(const struct stat& info) {
    return {.device = info.st_dev,
            .inode = info.st_ino,
            .size = static_cast<std::uint64_t>(info.st_size),
            .modified_s = info.st_mtim.tv_sec,
            .modified_ns = info.st_mtim.tv_nsec};
}

// The file that a write must reach. Also follows a link to a file that does not exist yet.
std::filesystem::path follow_links(std::filesystem::path path) {
    constexpr int most_links = 40; // like the kernel
    for (int i = 0; i < most_links; ++i) {
        std::error_code error;
        const std::filesystem::path target = std::filesystem::read_symlink(path, error);
        if (error) {
            break;
        }
        path = target.is_absolute() ? target : path.parent_path() / target;
    }
    return path;
}

bool write_all(int fd, std::string_view bytes) {
    while (!bytes.empty()) {
        const ssize_t written = ::write(fd, bytes.data(), bytes.size());
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written < 0) {
            return false;
        }
        bytes.remove_prefix(static_cast<std::size_t>(written));
    }
    return true;
}

std::expected<void, SaveError> write_content(int fd, const WriteContent& write) {
    int code = 0;
    const auto written = write([&](std::string_view part) {
        code = write_all(fd, part) ? 0 : errno;
        return code == 0;
    });
    if (code != 0) {
        return system_error(code);
    }
    return written;
}

bool copy_attributes(int from, int to) {
    const ssize_t names_size = ::flistxattr(from, nullptr, 0);
    if (names_size < 0) {
        return errno == ENOTSUP;
    }
    std::string names(static_cast<std::size_t>(names_size), '\0');
    const ssize_t got = ::flistxattr(from, names.data(), names.size());
    if (got < 0) {
        return false;
    }
    names.resize(static_cast<std::size_t>(got));
    std::vector<char> value;
    for (std::size_t at = 0; at < names.size(); at = names.find('\0', at) + 1) {
        const char* name = names.c_str() + at;
        const ssize_t size = ::fgetxattr(from, name, nullptr, 0);
        if (size < 0) {
            return false;
        }
        value.resize(static_cast<std::size_t>(size));
        const ssize_t length = ::fgetxattr(from, name, value.data(), value.size());
        if (length < 0 ||
            ::fsetxattr(to, name, value.data(), static_cast<std::size_t>(length), 0) != 0) {
            return false;
        }
    }
    return true;
}

// Gives the new file the owner, group, permissions and attributes of the old one.
bool copy_metadata(int from, const struct stat& old, int to) {
    struct stat now{};
    if (::fstat(to, &now) != 0 || now.st_uid != old.st_uid) {
        return false;
    }
    if (now.st_gid != old.st_gid && ::fchown(to, static_cast<uid_t>(-1), old.st_gid) != 0) {
        return false;
    }
    return ::fchmod(to, old.st_mode & 07777U) == 0 && copy_attributes(from, to);
}

// A file with a temporary name beside the target. Removed unless it gets the final name.
class TemporaryFile {
public:
    TemporaryFile(const std::filesystem::path& folder, bool is_private) {
        constexpr int attempts = 100;
        for (int i = 0; i < attempts && fd_ < 0; ++i) {
            std::array<unsigned char, 6> random{};
            if (::getentropy(random.data(), random.size()) != 0) {
                return;
            }
            std::string name = ".ord-";
            for (const unsigned char byte : random) {
                name.push_back(static_cast<char>('a' + (byte % 26)));
            }
            path_ = folder / name;
            fd_ = ::open(path_.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC,
                         is_private ? 0600 : 0666);
            if (fd_ < 0 && errno != EEXIST) {
                return;
            }
        }
    }
    ~TemporaryFile() {
        if (fd_ >= 0) {
            ::close(fd_);
            if (!renamed_) {
                ::unlink(path_.c_str());
            }
        }
    }
    TemporaryFile(const TemporaryFile&) = delete;
    TemporaryFile& operator=(const TemporaryFile&) = delete;

    int get() const { return fd_; }
    // With `replace` off, fails with EEXIST if the target exists.
    bool rename_to(const std::filesystem::path& target, bool replace) {
        renamed_ = ::renameat2(AT_FDCWD, path_.c_str(), AT_FDCWD, target.c_str(),
                               replace ? 0U : unsigned{RENAME_NOREPLACE}) == 0;
        if (!renamed_ && errno == EINVAL && !replace) { // not on this file system
            renamed_ = ::link(path_.c_str(), target.c_str()) == 0;
            if (renamed_) {
                ::unlink(path_.c_str());
            }
        }
        return renamed_;
    }

private:
    std::filesystem::path path_;
    int fd_ = -1;
    bool renamed_ = false;
};

void sync_folder(const std::filesystem::path& folder) {
    const Descriptor descriptor(::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (descriptor.get() >= 0) {
        ::fsync(descriptor.get());
    }
}

std::expected<FileStamp, SaveError> finish(int fd) {
    struct stat info{};
    if (::fsync(fd) != 0 || ::fstat(fd, &info) != 0) {
        return system_error(errno);
    }
    return stamp_from(info);
}

std::expected<FileStamp, SaveError> write_in_place(const std::filesystem::path& target,
                                                   const WriteContent& write) {
    // A dry run finds a character without a code, and the size that the disk must have.
    std::size_t size = 0;
    const auto counted = write([&](std::string_view part) {
        size += part.size();
        return true;
    });
    if (!counted) {
        return std::unexpected(counted.error());
    }
    const Descriptor file(::open(target.c_str(), O_WRONLY | O_CLOEXEC));
    if (file.get() < 0) {
        return system_error(errno);
    }
    if (size > 0 &&
        ::fallocate(file.get(), FALLOC_FL_KEEP_SIZE, 0, static_cast<off_t>(size)) != 0 &&
        (errno == ENOSPC || errno == EDQUOT || errno == EFBIG)) {
        return system_error(errno);
    }
    if (const auto written = write_content(file.get(), write); !written) {
        return std::unexpected(written.error());
    }
    if (::ftruncate(file.get(), static_cast<off_t>(size)) != 0) {
        return system_error(errno);
    }
    return finish(file.get());
}

struct Bytes {
    std::shared_ptr<const char> data;
    std::size_t size;
    FileStamp stamp;
};

} // namespace

FileStamp stamp_of(const std::filesystem::path& path) {
    struct stat info{};
    return ::stat(path.c_str(), &info) == 0 ? stamp_from(info) : FileStamp{};
}

std::expected<FileStamp, SaveError> save_file(const std::filesystem::path& path, const Text& text,
                                              TextFormat format,
                                              const std::optional<FileStamp>& expected) {
    return save_content(
        path,
        [&](const PutBytes& put) -> std::expected<void, SaveError> {
            const auto encoded = encode_text(text, format, put);
            if (!encoded) {
                return std::unexpected(SaveError{.kind = SaveError::Kind::Unencodable,
                                                 .offset = encoded.error().offset});
            }
            return {};
        },
        expected);
}

std::expected<FileStamp, SaveError> save_content(const std::filesystem::path& path,
                                                 const WriteContent& write,
                                                 const std::optional<FileStamp>& expected) {
    const std::filesystem::path target = follow_links(path);
    const std::filesystem::path folder =
        target.has_parent_path() ? target.parent_path() : std::filesystem::path(".");
    const auto changed = [&] { return expected && stamp_of(target) != *expected; };
    if (changed()) {
        return std::unexpected(SaveError{.kind = SaveError::Kind::ChangedOnDisk});
    }

    struct stat old{};
    const bool exists = ::stat(target.c_str(), &old) == 0;
    if (!exists && errno != ENOENT) {
        return system_error(errno);
    }
    if (exists && S_ISDIR(old.st_mode)) {
        return system_error(EISDIR);
    }
    if (exists && !S_ISREG(old.st_mode)) {
        return system_error(EINVAL);
    }
    // A rename would also replace a file that is read-only.
    if (exists && ::access(target.c_str(), W_OK) != 0) {
        return system_error(errno);
    }

    if (exists && old.st_nlink > 1) {
        return write_in_place(target, write);
    }
    TemporaryFile file(folder, exists);
    if (file.get() < 0) {
        const int code = errno;
        return exists ? write_in_place(target, write) : system_error(code);
    }
    if (exists) {
        const Descriptor original(::open(target.c_str(), O_RDONLY | O_CLOEXEC));
        if (original.get() < 0 || !copy_metadata(original.get(), old, file.get())) {
            return write_in_place(target, write);
        }
    }
    if (const auto written = write_content(file.get(), write); !written) {
        return std::unexpected(written.error());
    }
    const auto stamp = finish(file.get());
    if (!stamp) {
        return stamp;
    }
    if (changed()) { // while the new file was written
        return std::unexpected(SaveError{.kind = SaveError::Kind::ChangedOnDisk});
    }
    const bool must_be_new = expected && *expected == FileStamp{};
    if (!file.rename_to(target, !must_be_new)) {
        if (must_be_new && errno == EEXIST) {
            return std::unexpected(SaveError{.kind = SaveError::Kind::ChangedOnDisk});
        }
        return system_error(errno);
    }
    sync_folder(folder);
    return stamp;
}

namespace {

std::expected<Bytes, std::error_code> read_all(const std::filesystem::path& path) {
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
    return Bytes{.data = std::shared_ptr<const char>(data, data.get()),
                 .size = used,
                 .stamp = stamp_from(info)};
}

} // namespace

std::expected<Text, std::error_code> load_bytes(const std::filesystem::path& path) {
    return read_all(path).transform([](const Bytes& b) { return Text::adopt(b.data, b.size); });
}

std::expected<FileContent, std::error_code> load_file(const std::filesystem::path& path) {
    return read_all(path).transform([](const Bytes& bytes) {
        DecodedText decoded = decode_text(bytes.data, bytes.size);
        return FileContent{.text = std::move(decoded.text),
                           .format = decoded.format,
                           .stamp = bytes.stamp,
                           .binary = decoded.binary};
    });
}

} // namespace ord
