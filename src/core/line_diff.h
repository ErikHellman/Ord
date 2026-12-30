// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/text.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace ord {

// Lines of the old text and those that are in their place now. One of the two can be empty.
struct LineChange {
    enum class Kind : std::uint8_t { Added, Changed, Deleted };

    std::size_t old_begin = 0;
    std::size_t old_end = 0;
    std::size_t begin = 0; // in the new text
    std::size_t end = 0;

    Kind kind() const {
        return old_begin == old_end ? Kind::Added : begin == end ? Kind::Deleted : Kind::Changed;
    }
    bool operator==(const LineChange&) const = default;
};

// The smallest set of changes, in ascending order. If two parts are too different, they become
// one change. The kind of a line break does not matter.
std::vector<LineChange> diff_lines(const Text& before, const Text& now);

// The lines of a text, without an empty one after the last line break
std::size_t shown_lines(const Text& text);

// After `added` lines came (or went) at `line`, moves the changes below it, until a new diff is
// ready.
void move_changes(std::vector<LineChange>& changes, std::size_t line, std::ptrdiff_t added);

} // namespace ord
