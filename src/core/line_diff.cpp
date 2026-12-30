// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/line_diff.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>

namespace ord {
namespace {

// The time and the memory grow with the square of this number of different lines.
constexpr std::ptrdiff_t most_steps = 2'000;

using Lines = std::vector<std::uint32_t>;

// Gives equal lines the same number.
class Numbers {
public:
    Lines of(std::string_view text, std::size_t lines) {
        Lines result;
        result.reserve(lines);
        for (std::size_t at = 0; result.size() < lines;) {
            const std::size_t end = std::min(text.find('\n', at), text.size());
            std::string_view line = text.substr(at, end - at);
            if (line.ends_with('\r')) {
                line.remove_suffix(1);
            }
            result.push_back(numbers_.try_emplace(line, static_cast<std::uint32_t>(numbers_.size()))
                                 .first->second);
            at = std::min(end + 1, text.size());
        }
        return result;
    }

private:
    std::unordered_map<std::string_view, std::uint32_t> numbers_;
};

// The algorithm of Myers. Calls `same` with each pair of equal lines, from the end to the start.
// Gives false if there are too many differences.
template <typename Same>
bool compare(std::span<const std::uint32_t> a, std::span<const std::uint32_t> b, Same same) {
    const auto n = static_cast<std::ptrdiff_t>(a.size());
    const auto m = static_cast<std::ptrdiff_t>(b.size());
    const std::ptrdiff_t limit = std::min(n + m, most_steps);
    // For each number of steps, how far each diagonal from -d to d comes in `a`
    std::vector<std::vector<std::int32_t>> reached;
    const auto get = [](const std::vector<std::int32_t>& row, std::ptrdiff_t d, std::ptrdiff_t k) {
        return static_cast<std::ptrdiff_t>(row[static_cast<std::size_t>(k + d)]);
    };
    const auto down = [&get](const std::vector<std::int32_t>& row, std::ptrdiff_t d,
                             std::ptrdiff_t k) { // `row` is of d - 1
        return k == -d || (k != d && get(row, d - 1, k - 1) < get(row, d - 1, k + 1));
    };
    std::ptrdiff_t steps = -1;
    for (std::ptrdiff_t d = 0; d <= limit && steps < 0; ++d) {
        std::vector<std::int32_t> row(static_cast<std::size_t>((2 * d) + 1), -1);
        for (std::ptrdiff_t k = -d; k <= d; k += 2) {
            std::ptrdiff_t x = 0;
            if (d > 0) {
                const std::vector<std::int32_t>& last = reached.back();
                x = down(last, d, k) ? get(last, d - 1, k + 1) : get(last, d - 1, k - 1) + 1;
            }
            std::ptrdiff_t y = x - k;
            while (x < n && y < m && y >= 0 &&
                   a[static_cast<std::size_t>(x)] == b[static_cast<std::size_t>(y)]) {
                ++x;
                ++y;
            }
            row[static_cast<std::size_t>(k + d)] = static_cast<std::int32_t>(x);
            if (x >= n && y >= m) {
                steps = d;
                break;
            }
        }
        reached.push_back(std::move(row));
    }
    if (steps < 0) {
        return false;
    }
    std::ptrdiff_t x = n;
    std::ptrdiff_t y = m;
    for (std::ptrdiff_t d = steps; d >= 0; --d) {
        std::ptrdiff_t before_x = 0;
        std::ptrdiff_t before_y = 0;
        if (d > 0) {
            const std::ptrdiff_t k = x - y;
            const auto& last = reached[static_cast<std::size_t>(d - 1)];
            const std::ptrdiff_t before_k = down(last, d, k) ? k + 1 : k - 1;
            before_x = get(last, d - 1, before_k);
            before_y = before_x - before_k;
        }
        while (x > before_x && y > before_y) {
            --x;
            --y;
            same(static_cast<std::size_t>(x), static_cast<std::size_t>(y));
        }
        x = before_x;
        y = before_y;
    }
    return true;
}

} // namespace

std::size_t shown_lines(const Text& text) {
    const std::size_t lines = text.line_count();
    return text.line_start(lines - 1) == text.size() ? lines - 1 : lines;
}

std::vector<LineChange> diff_lines(const Text& before, const Text& now) {
    const std::size_t old_lines = shown_lines(before);
    const std::size_t new_lines = shown_lines(now);
    // Most of a text is the same, so the work is only for the part that is not.
    const CommonParts same = common_parts(before, now);
    if (same.prefix == before.size() && same.prefix == now.size()) {
        return {};
    }
    const std::size_t first = before.line_of(same.prefix);
    // A line can end with a part of the same suffix, so it is not the same.
    const auto after = [&same](const Text& text) {
        return text.line_of(text.size() - same.suffix) + 1;
    };
    const std::size_t old_last = std::min(after(before), old_lines);
    const std::size_t new_last = std::min(after(now), new_lines);
    const auto part = [](const Text& text, std::size_t from, std::size_t to) {
        const std::size_t begin = text.line_start(std::min(from, text.line_count() - 1));
        const std::size_t end = to < text.line_count() ? text.line_start(to) : text.size();
        return text.substr(begin, std::max(begin, end) - begin);
    };
    const std::size_t old_count = old_last - std::min(first, old_last);
    const std::size_t new_count = new_last - std::min(first, new_last);
    const std::string old_part = part(before, first, old_last);
    const std::string new_part = part(now, first, new_last);
    Numbers numbers;
    const Lines a = numbers.of(old_part, old_count);
    const Lines b = numbers.of(new_part, new_count);

    std::vector<std::pair<std::size_t, std::size_t>> pairs;
    const bool complete =
        compare(a, b, [&pairs](std::size_t x, std::size_t y) { pairs.emplace_back(x, y); });
    if (!complete) {
        pairs.clear();
    }
    std::ranges::reverse(pairs);
    pairs.emplace_back(a.size(), b.size());
    std::vector<LineChange> changes;
    std::size_t x = 0;
    std::size_t y = 0;
    for (const auto& [next_x, next_y] : pairs) {
        if (next_x > x || next_y > y) {
            changes.push_back({.old_begin = first + x,
                               .old_end = first + next_x,
                               .begin = first + y,
                               .end = first + next_y});
        }
        x = next_x + 1;
        y = next_y + 1;
    }
    return changes;
}

void move_changes(std::vector<LineChange>& changes, std::size_t line, std::ptrdiff_t added) {
    if (added == 0) {
        return;
    }
    const auto move = [added, line](std::size_t place) {
        const auto moved = static_cast<std::ptrdiff_t>(place) + added;
        return static_cast<std::size_t>(std::max(moved, static_cast<std::ptrdiff_t>(line)));
    };
    for (LineChange& change : changes) {
        if (change.begin > line) {
            change.begin = move(change.begin);
        }
        if (change.end > line) {
            change.end = move(change.end);
        }
        change.end = std::max(change.end, change.begin);
    }
}

} // namespace ord
