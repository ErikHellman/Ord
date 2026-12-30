// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/large_text.h"

#include "core/file_kind.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <utility>

namespace ord {
namespace {

constexpr std::size_t group_size = std::size_t{256} * 1024;
constexpr std::size_t part_size = std::size_t{8} * 1024 * 1024; // for one core at a time
constexpr std::size_t step = std::size_t{64} * 1024;
// A line that is longer waits for count().
constexpr std::uint64_t far = std::uint64_t{1024} * 1024;

std::uint64_t breaks_in(const char* data, std::size_t size) {
    return static_cast<std::uint64_t>(std::count(data, data + size, '\n'));
}

unsigned cores() {
    return std::clamp(std::thread::hardware_concurrency(), 1U, 16U);
}

} // namespace

std::uint64_t largest_file_to_edit() {
    const auto pages = static_cast<std::uint64_t>(std::max(::sysconf(_SC_PHYS_PAGES), 0L));
    const std::uint64_t memory =
        pages * static_cast<std::uint64_t>(std::max(::sysconf(_SC_PAGESIZE), 0L));
    // Less than 16 or 32 GB remain after what the firmware takes.
    constexpr std::uint64_t gigabyte = 1'000'000'000;
    return memory > 30 * gigabyte ? gigabyte : memory > 15 * gigabyte ? gigabyte / 2 : gigabyte / 4;
}

bool is_large_file(const std::filesystem::path& file) {
    struct stat info{};
    return ::stat(file.c_str(), &info) == 0 && S_ISREG(info.st_mode) &&
           std::cmp_greater_equal(info.st_size, large_file_size);
}

std::expected<std::unique_ptr<LargeText>, std::error_code>
LargeText::open(const std::filesystem::path& file) {
    const int descriptor = ::open(file.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK); // NOLINT
    if (descriptor < 0) {
        return std::unexpected(std::error_code(errno, std::system_category()));
    }
    std::unique_ptr<LargeText> text(new LargeText(descriptor));
    struct stat info{};
    if (::fstat(descriptor, &info) != 0) {
        return std::unexpected(std::error_code(errno, std::system_category()));
    }
    if (!S_ISREG(info.st_mode)) {
        return std::unexpected(std::make_error_code(std::errc::not_supported));
    }
    text->size_ = static_cast<std::uint64_t>(info.st_size);
    return text;
}

LargeText::~LargeText() {
    ::close(descriptor_);
}

std::size_t LargeText::readTo(std::uint64_t offset, char* to, std::size_t count) const {
    std::size_t done = 0;
    while (done < count) {
        const ssize_t size =
            ::pread(descriptor_, to + done, count - done, static_cast<off_t>(offset + done));
        if (size > 0) {
            done += static_cast<std::size_t>(size);
        } else if (size == 0 || errno != EINTR) {
            break; // the file can be shorter now
        }
    }
    return done;
}

std::string LargeText::read(std::uint64_t offset, std::size_t count) const {
    const std::uint64_t all = size();
    std::string result;
    if (offset >= all) {
        return result;
    }
    result.resize_and_overwrite(
        static_cast<std::size_t>(std::min<std::uint64_t>(count, all - offset)),
        [&](char* data, std::size_t size) { return readTo(offset, data, size); });
    return result;
}

bool LargeText::is_text() const {
    const std::string first = read(0, step);
    return !first.contains('\0') && !is_pdf(first);
}

LargeText::Line LargeText::line(std::uint64_t begin) const {
    Line result{.begin = begin};
    result.text = read(begin, longest_line + 1);
    if (const std::size_t end = result.text.find('\n'); end != std::string::npos) {
        result.text.resize(end);
        result.next = begin + end + 1;
    } else if (result.text.size() > longest_line) {
        result.cut = true;
        result.text.resize(longest_line);
        while (!result.text.empty() &&
               (static_cast<unsigned char>(result.text.back()) & 0xC0U) == 0x80U) {
            result.text.pop_back(); // not a part of a character
        }
        if (!result.text.empty() && static_cast<unsigned char>(result.text.back()) >= 0xC0U) {
            result.text.pop_back();
        }
        std::array<char, step> part{};
        const std::uint64_t all = size();
        std::uint64_t at = begin + longest_line;
        while (at < all && !result.next) {
            const std::size_t count = readTo(at, part.data(), part.size());
            if (count == 0) {
                break;
            }
            if (const void* found = std::memchr(part.data(), '\n', count)) {
                result.next =
                    at + static_cast<std::uint64_t>(static_cast<const char*>(found) - part.data()) +
                    1;
                break;
            }
            at += count;
            // The next group with a line break
            const std::scoped_lock lock(mutex_);
            auto group = static_cast<std::size_t>(at / group_size);
            if (at >= counted_) {
                if (at - begin > far) {
                    break;
                }
            } else if (group + 1 < breaks_.size()) {
                const auto more =
                    std::upper_bound(breaks_.begin() + static_cast<std::ptrdiff_t>(group) + 1,
                                     breaks_.end(), breaks_[group]);
                group = static_cast<std::size_t>(more - breaks_.begin()) - 1;
                at = std::max(at, std::uint64_t{group} * group_size);
            }
        }
    }
    if (result.text.ends_with('\r')) {
        result.text.pop_back();
    }
    return result;
}

std::uint64_t LargeText::line_start(std::uint64_t offset) const {
    offset = std::min(offset, size());
    std::uint64_t at = offset;
    std::array<char, step> part{};
    while (at > 0) {
        // The parts start where groups start.
        const auto count = static_cast<std::size_t>(at % step == 0 ? step : at % step);
        const std::size_t read = readTo(at - count, part.data(), count);
        if (const void* found = ::memrchr(part.data(), '\n', read)) {
            return at - count +
                   static_cast<std::uint64_t>(static_cast<const char*>(found) - part.data()) + 1;
        }
        at -= count;
        if (at % group_size == 0) {
            const std::scoped_lock lock(mutex_);
            const auto group = static_cast<std::size_t>(at / group_size);
            if (group >= breaks_.size()) {
                if (offset - at > far) {
                    return at;
                }
                continue;
            }
            // The first group with this number of breaks before it is behind the last break.
            const auto same = std::lower_bound(
                breaks_.begin(), breaks_.begin() + static_cast<std::ptrdiff_t>(group) + 1,
                breaks_[group]);
            at = std::min(at, static_cast<std::uint64_t>(same - breaks_.begin()) * group_size);
        }
    }
    return 0;
}

std::optional<std::uint64_t> LargeText::line_before(std::uint64_t begin) const {
    return begin == 0 ? std::nullopt : std::optional(line_start(begin - 1));
}

// ---------------------------------------------------------------- numbers

void LargeText::count(const std::stop_token& stop,
                      const std::function<void(std::uint64_t)>& progress) {
    const unsigned threads = cores();
    std::vector<std::vector<std::uint64_t>> results(threads);
    while (!stop.stop_requested()) {
        const std::uint64_t from = counted();
        const std::uint64_t all = size();
        if (from >= all) {
            return;
        }
        // The first part ends with a group, so that all others start with one.
        const std::uint64_t first_end = (from / group_size + 1) * group_size;
        const auto part = [&](unsigned index) -> std::pair<std::uint64_t, std::uint64_t> {
            if (first_end >= all || from % group_size != 0) {
                return index == 0 ? std::pair(from, std::min(first_end, all)) : std::pair(all, all);
            }
            const std::uint64_t begin = from + (std::uint64_t{index} * part_size);
            return {std::min(begin, all), std::min(begin + part_size, all)};
        };
        const auto work = [&](unsigned index) {
            const auto [begin, end] = part(index);
            std::vector<std::uint64_t>& counts = results[index];
            counts.clear();
            std::string buffer;
            buffer.resize_and_overwrite(group_size, [](char*, std::size_t size) { return size; });
            for (std::uint64_t at = begin; at < end && !stop.stop_requested(); at += group_size) {
                const auto wanted =
                    static_cast<std::size_t>(std::min<std::uint64_t>(group_size, end - at));
                counts.push_back(breaks_in(buffer.data(), readTo(at, buffer.data(), wanted)));
            }
        };
        {
            std::vector<std::jthread> workers;
            for (unsigned i = 1; i < threads && part(i).first < part(i).second; ++i) {
                workers.emplace_back(work, i);
            }
            work(0);
        }
        if (stop.stop_requested()) {
            return;
        }
        {
            const std::scoped_lock lock(mutex_);
            for (unsigned i = 0; i < threads; ++i) {
                const auto [begin, end] = part(i);
                std::uint64_t at = begin;
                for (std::size_t j = 0; at < end; ++j) {
                    at = std::min<std::uint64_t>(at + group_size, end);
                    all_breaks_ += results[i][j];
                    if (at % group_size == 0) {
                        breaks_.push_back(all_breaks_);
                    }
                }
                counted_ = std::max(counted_, end > begin ? end : 0);
            }
        }
        progress(counted());
    }
}

std::uint64_t LargeText::counted() const {
    const std::scoped_lock lock(mutex_);
    return counted_;
}

std::uint64_t LargeText::line_breaks() const {
    const std::scoped_lock lock(mutex_);
    return all_breaks_;
}

std::optional<std::uint64_t> LargeText::number_of(std::uint64_t offset) const {
    const auto group = static_cast<std::size_t>(offset / group_size);
    std::uint64_t before = 0;
    {
        const std::scoped_lock lock(mutex_);
        if (offset > counted_ || group >= breaks_.size()) {
            return std::nullopt;
        }
        before = breaks_[group];
    }
    const std::uint64_t begin = std::uint64_t{group} * group_size;
    const std::string part = read(begin, static_cast<std::size_t>(offset - begin));
    return before + breaks_in(part.data(), part.size());
}

std::optional<std::uint64_t> LargeText::line_at(std::uint64_t number) const {
    if (number == 0) {
        return 0;
    }
    std::size_t group = 0;
    std::uint64_t missing = 0; // line breaks to pass in the group
    {
        const std::scoped_lock lock(mutex_);
        if (number > all_breaks_) {
            return std::nullopt;
        }
        const auto after = std::ranges::lower_bound(breaks_, number);
        group = static_cast<std::size_t>(after - breaks_.begin()) - 1;
        missing = number - breaks_[group];
    }
    const std::uint64_t begin = std::uint64_t{group} * group_size;
    const std::string part = read(begin, group_size);
    std::size_t at = 0;
    while (missing > 0) {
        at = part.find('\n', at);
        if (at == std::string::npos) {
            return std::nullopt; // the file changed
        }
        ++at;
        --missing;
    }
    return begin + at;
}

bool LargeText::is_writable() const {
    struct stat info{};
    return ::fstat(descriptor_, &info) == 0 && (info.st_mode & S_IWUSR) != 0;
}

LargeText::Growth LargeText::look(const std::filesystem::path& file) {
    struct stat ours{};
    if (::fstat(descriptor_, &ours) != 0) {
        return Growth::None;
    }
    struct stat now{};
    const bool exists = ::stat(file.c_str(), &now) == 0;
    const auto size = static_cast<std::uint64_t>(ours.st_size);
    if ((exists && (now.st_ino != ours.st_ino || now.st_dev != ours.st_dev)) || size < size_) {
        return Growth::New;
    }
    return size_.exchange(size) < size ? Growth::Longer : Growth::None;
}

// ---------------------------------------------------------------- find

void LargeText::find(const Pattern& pattern, std::uint64_t from, std::size_t limit,
                     const std::stop_token& stop, const std::function<bool(Found)>& found) const {
    const unsigned threads = cores();
    const std::uint64_t all = size();
    std::size_t count = 0;
    // Each part begins and ends with a line. A match cannot go over a line that is longer than
    // some megabytes.
    const auto cut = [&](std::uint64_t at) {
        if (at >= all) {
            return all;
        }
        std::array<char, step> part{};
        for (std::uint64_t i = at; i < std::min(all, at + part_size); i += part.size()) {
            const std::size_t size = readTo(i, part.data(), part.size());
            if (const void* end = std::memchr(part.data(), '\n', size)) {
                return i + static_cast<std::uint64_t>(static_cast<const char*>(end) - part.data()) +
                       1;
            }
        }
        return std::min(all, at + part_size);
    };
    if (from >= all) {
        found({.searched = all});
    }
    while (from < all && !stop.stop_requested()) {
        std::vector<std::uint64_t> ends;
        for (std::uint64_t at = from; ends.size() < threads && at < all;) {
            at = cut(at + part_size);
            ends.push_back(at);
        }
        std::vector<Found> results(ends.size());
        const auto work = [&](std::size_t index) {
            const std::uint64_t begin = index == 0 ? from : ends[index - 1];
            const auto size = static_cast<std::size_t>(ends[index] - begin);
            const std::shared_ptr<char[]> data = std::make_shared_for_overwrite<char[]>(size);
            const std::size_t read = readTo(begin, data.get(), size);
            const Text text = Text::adopt(std::shared_ptr<const char>(data, data.get()), read);
            Matches matches = pattern.find_all(text, limit, stop);
            Found& result = results[index];
            result.more = matches.more;
            result.too_complex = matches.too_complex;
            const std::string_view view(data.get(), read);
            for (Match& match : matches.list) {
                const std::size_t before =
                    match.begin == 0 ? std::string_view::npos : view.rfind('\n', match.begin - 1);
                const std::uint64_t line =
                    begin + (before == std::string_view::npos ? 0 : before + 1);
                if (result.lines.empty() || result.lines.back() != line) {
                    result.lines.push_back(line);
                }
                match.begin += begin;
                match.end += begin;
            }
            result.matches = std::move(matches.list);
            result.searched = ends[index];
        };
        {
            std::vector<std::jthread> workers;
            for (std::size_t i = 1; i < ends.size(); ++i) {
                workers.emplace_back(work, i);
            }
            work(0);
        }
        for (Found& result : results) {
            if (stop.stop_requested()) {
                return;
            }
            count += result.matches.size();
            result.more = result.more || count >= limit;
            const bool last = result.more || result.too_complex;
            if (!found(std::move(result)) || last) {
                return;
            }
        }
        from = ends.back();
    }
}

} // namespace ord
