// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/hex_file.h"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <fcntl.h>
#include <functional>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace ord {
namespace {

constexpr std::size_t part_size = std::size_t{1024} * 1024;

char lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

std::optional<unsigned> digit(char c) {
    if (c >= '0' && c <= '9') {
        return static_cast<unsigned>(c - '0');
    }
    const char letter = lower(c);
    if (letter >= 'a' && letter <= 'f') {
        return static_cast<unsigned>(letter - 'a') + 10;
    }
    return std::nullopt;
}

std::string_view trimmed(std::string_view text) {
    constexpr std::string_view spaces = " \t\r\n";
    const std::size_t begin = text.find_first_not_of(spaces);
    if (begin == std::string_view::npos) {
        return {};
    }
    return text.substr(begin, text.find_last_not_of(spaces) - begin + 1);
}

bool is_hex_prefix(std::string_view text) {
    return text.starts_with("0x") || text.starts_with("0X");
}

} // namespace

class HexFile::Descriptor {
public:
    explicit Descriptor(int fd) : fd_(fd) {}
    ~Descriptor() { ::close(fd_); }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    int get() const { return fd_; }

private:
    int fd_;
};

std::expected<HexFile, std::error_code> HexFile::open(const std::filesystem::path& file) {
    // Without O_NONBLOCK, a pipe would wait for its other end.
    const int fd = ::open(file.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK); // NOLINT
    if (fd < 0) {
        return std::unexpected(std::error_code(errno, std::generic_category()));
    }
    auto descriptor = std::make_shared<const Descriptor>(fd);
    struct stat info{};
    if (::fstat(fd, &info) != 0) {
        return std::unexpected(std::error_code(errno, std::generic_category()));
    }
    if (!S_ISREG(info.st_mode)) {
        return std::unexpected(std::make_error_code(std::errc::not_supported));
    }
    const FileStamp stamp{.device = info.st_dev,
                          .inode = info.st_ino,
                          .size = static_cast<std::uint64_t>(info.st_size),
                          .modified_s = info.st_mtim.tv_sec,
                          .modified_ns = info.st_mtim.tv_nsec};
    return HexFile(std::move(descriptor), stamp.size, stamp);
}

std::string HexFile::readDisk(std::uint64_t offset, std::size_t count) const {
    if (offset >= size_) {
        return {};
    }
    std::string bytes(static_cast<std::size_t>(std::min<std::uint64_t>(count, size_ - offset)),
                      '\0');
    std::size_t done = 0;
    while (done < bytes.size()) {
        const ssize_t got = ::pread(file_->get(), bytes.data() + done, bytes.size() - done,
                                    static_cast<off_t>(offset + done));
        if (got > 0) {
            done += static_cast<std::size_t>(got);
        } else if (got == 0 || errno != EINTR) {
            break; // the file can be shorter now
        }
    }
    bytes.resize(done);
    return bytes;
}

std::string HexFile::read(std::uint64_t offset, std::size_t count) const {
    std::string bytes = readDisk(offset, count);
    for (auto change = changes_.lower_bound(offset);
         change != changes_.end() && change->first - offset < bytes.size(); ++change) {
        bytes[static_cast<std::size_t>(change->first - offset)] = change->second;
    }
    return bytes;
}

void HexFile::put(std::uint64_t offset, std::string_view bytes) {
    const std::string disk = readDisk(offset, bytes.size());
    for (std::size_t i = 0; i < disk.size(); ++i) {
        if (bytes[i] == disk[i]) {
            changes_.erase(offset + i);
        } else {
            changes_[offset + i] = bytes[i];
        }
    }
}

void HexFile::replace(std::uint64_t offset, std::string_view bytes, bool new_step) {
    std::string before = read(offset, bytes.size());
    bytes = bytes.substr(0, before.size());
    if (bytes == before) {
        return;
    }
    put(offset, bytes);
    redo_.clear();
    if (!new_step && !undo_.empty()) {
        Step& last = undo_.back();
        const std::uint64_t end = last.offset + last.after.size();
        if (offset >= last.offset && offset <= end) {
            // The second digit of a byte changes what the first one wrote.
            const auto at = static_cast<std::size_t>(offset - last.offset);
            const std::size_t same = std::min(last.after.size() - at, bytes.size());
            last.after.replace(at, same, bytes);
            last.before.append(before, same);
            return;
        }
    }
    undo_.push_back({.offset = offset, .before = std::move(before), .after = std::string(bytes)});
}

void HexFile::take_changes(const HexFile& other) {
    for (const auto& [offset, byte] : other.changes_) {
        put(offset, {&byte, 1});
    }
    undo_ = other.undo_;
    redo_ = other.redo_;
}

std::optional<std::uint64_t> HexFile::undo() {
    if (undo_.empty()) {
        return std::nullopt;
    }
    Step step = std::move(undo_.back());
    undo_.pop_back();
    put(step.offset, step.before);
    redo_.push_back(std::move(step));
    return redo_.back().offset;
}

std::optional<std::uint64_t> HexFile::redo() {
    if (redo_.empty()) {
        return std::nullopt;
    }
    Step step = std::move(redo_.back());
    redo_.pop_back();
    put(step.offset, step.after);
    undo_.push_back(std::move(step));
    return undo_.back().offset;
}

std::optional<std::uint64_t> HexFile::find(const Query& query, std::uint64_t from, bool forward,
                                           const std::stop_token& stop) const {
    const std::size_t length = query.bytes.size();
    if (length == 0 || length > size_ || length > part_size) {
        return std::nullopt;
    }
    std::string wanted = query.bytes;
    const auto fold = [&query](std::string& bytes) {
        if (!query.match_case) {
            std::ranges::transform(bytes, bytes.begin(), lower);
        }
    };
    fold(wanted);
    const std::uint64_t places = size_ - length + 1; // where it can start
    from = std::min(from, places);
    // Looks at the starts in [begin, end).
    const auto look = [&](std::uint64_t begin, std::uint64_t end) -> std::optional<std::uint64_t> {
        const std::boyer_moore_horspool_searcher searcher(wanted.begin(), wanted.end());
        while (begin < end && !stop.stop_requested()) {
            const std::uint64_t count = std::min<std::uint64_t>(part_size, end - begin);
            const std::uint64_t start = forward ? begin : end - count;
            std::string bytes = read(start, static_cast<std::size_t>(count) + length - 1);
            fold(bytes);
            if (forward) {
                const auto found = std::search(bytes.begin(), bytes.end(), searcher);
                if (found != bytes.end()) {
                    return start + static_cast<std::uint64_t>(found - bytes.begin());
                }
                begin += count;
            } else {
                const std::size_t found = bytes.rfind(wanted);
                if (found != std::string::npos) {
                    return start + found;
                }
                end = start;
            }
        }
        return std::nullopt;
    };
    const auto first = forward ? look(from, places) : look(0, from);
    return first ? first : forward ? look(0, from) : look(from, places);
}

std::expected<FileStamp, SaveError> HexFile::save(const std::filesystem::path& file,
                                                  const std::optional<FileStamp>& expected) const {
    return save_content(
        file,
        [this](const PutBytes& put) -> std::expected<void, SaveError> {
            for (std::uint64_t at = 0; at < size_;) {
                const std::string bytes = read(at, part_size);
                if (bytes.size() < std::min<std::uint64_t>(part_size, size_ - at)) {
                    return std::unexpected(SaveError{.kind = SaveError::Kind::ChangedOnDisk});
                }
                if (!put(bytes)) {
                    break; // the caller knows why
                }
                at += bytes.size();
            }
            return {};
        },
        expected);
}

std::optional<std::string> parse_hex_bytes(std::string_view text) {
    std::string bytes;
    text = trimmed(text);
    while (!text.empty()) {
        std::string_view word = text.substr(0, text.find_first_of(" \t\r\n,"));
        text.remove_prefix(word.size());
        const std::size_t next = text.find_first_not_of(" \t\r\n,");
        text.remove_prefix(std::min(next, text.size()));
        if (is_hex_prefix(word)) {
            word.remove_prefix(2);
        }
        if (word.empty() || word.size() % 2 != 0) {
            return std::nullopt;
        }
        for (std::size_t i = 0; i < word.size(); i += 2) {
            const auto high = digit(word[i]);
            const auto low = digit(word[i + 1]);
            if (!high || !low) {
                return std::nullopt;
            }
            bytes.push_back(static_cast<char>((*high * 16) + *low));
        }
    }
    return bytes.empty() ? std::nullopt : std::optional(std::move(bytes));
}

std::optional<std::uint64_t> parse_offset(std::string_view text) {
    text = trimmed(text);
    int base = 10;
    if (is_hex_prefix(text)) {
        text.remove_prefix(2);
        base = 16;
    } else if (text.ends_with('h') || text.ends_with('H')) {
        text.remove_suffix(1);
        base = 16;
    }
    std::uint64_t value = 0;
    const char* const end = std::to_address(text.end());
    const auto [stopped, error] = std::from_chars(std::to_address(text.begin()), end, value, base);
    return !text.empty() && error == std::errc() && stopped == end ? std::optional(value)
                                                                   : std::nullopt;
}

std::string hex_text(std::string_view bytes) {
    constexpr std::string_view digits = "0123456789ABCDEF";
    std::string text;
    text.reserve(bytes.size() * 3);
    for (const char byte : bytes) {
        const auto value = static_cast<unsigned char>(byte);
        if (!text.empty()) {
            text += ' ';
        }
        text += digits[value / 16];
        text += digits[value % 16];
    }
    return text;
}

std::string printable_text(std::string_view bytes) {
    std::string text(bytes);
    std::ranges::replace_if(text, [](char c) { return c < ' ' || c > '~'; }, '.');
    return text;
}

} // namespace ord
