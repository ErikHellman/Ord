// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/file.h"
#include "core/search.h"

#include <atomic>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <system_error>
#include <vector>

namespace ord {

// A file from this size on can open without being read.
constexpr std::uint64_t large_file_size = 50'000'000;
// The largest file that the editor opens. It depends on the memory of the computer.
std::uint64_t largest_file_to_edit();

bool is_large_file(const std::filesystem::path& file);

// A text file of any size. It stays on the disk: only the parts that somebody asks for are read,
// and lines are known by the offset of their first byte. All functions are for any thread.
class LargeText {
public:
    // Only this part of a longer line is shown.
    static constexpr std::size_t longest_line = 10'000;

    struct Line {
        std::uint64_t begin = 0;
        std::string text; // without the line break
        bool cut = false; // it is longer
        // The line after it. Nothing at the end of the file, or if it is so far away that
        // count() must find it first.
        std::optional<std::uint64_t> next;
    };
    enum class Growth : std::uint8_t { None, Longer, New };

    static std::expected<std::unique_ptr<LargeText>, std::error_code>
    open(const std::filesystem::path& file);

    LargeText(const LargeText&) = delete;
    LargeText& operator=(const LargeText&) = delete;
    ~LargeText();

    std::uint64_t size() const { return size_.load(); }
    std::string read(std::uint64_t offset, std::size_t count) const;
    // False for a file with zero bytes at its start, for example UTF-16
    bool is_text() const;

    Line line(std::uint64_t begin) const;
    // The start of the line of this place. A search that is too long ends in the line.
    std::uint64_t line_start(std::uint64_t offset) const;
    std::optional<std::uint64_t> line_before(std::uint64_t begin) const;

    // Counts the lines, on all cores. `progress` gets the bytes that are counted.
    void count(const std::stop_token& stop, const std::function<void(std::uint64_t)>& progress);
    std::uint64_t counted() const;     // bytes
    std::uint64_t line_breaks() const; // in this part
    // Numbers start at 0. Nothing for a part that is not counted yet.
    std::optional<std::uint64_t> number_of(std::uint64_t offset) const;
    std::optional<std::uint64_t> line_at(std::uint64_t number) const;

    bool is_writable() const; // by its owner

    // Looks at the disk. New: the file is shorter or another one, and this object shows the old.
    Growth look(const std::filesystem::path& file);

    struct Found {
        std::vector<Match> matches;
        std::vector<std::uint64_t> lines; // that have a match
        std::uint64_t searched = 0;       // up to here
        bool more = false;                // than the limit
        bool too_complex = false;
    };
    // Searches from the start of a line, on all cores. `found` gets the results in their order.
    // It returns false to stop.
    void find(const Pattern& pattern, std::uint64_t from, std::size_t limit,
              const std::stop_token& stop, const std::function<bool(Found)>& found) const;

private:
    explicit LargeText(int descriptor) : descriptor_(descriptor) {}
    std::size_t readTo(std::uint64_t offset, char* to, std::size_t count) const;
    // Line breaks in the groups before this one, and in all
    std::optional<std::uint64_t> breaksBefore(std::size_t group) const;

    int descriptor_;
    std::atomic<std::uint64_t> size_ = 0;
    mutable std::mutex mutex_;
    std::vector<std::uint64_t> breaks_{0}; // before each group of bytes that is counted
    std::uint64_t counted_ = 0;            // can end in a group
    std::uint64_t all_breaks_ = 0;
};

} // namespace ord
