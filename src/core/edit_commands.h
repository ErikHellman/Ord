// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/language.h"
#include "core/text_buffer.h"

#include <string>
#include <vector>

namespace ord {

// What a command changes, for all carets together. Ascending, without overlap.
class EditPlan {
public:
    void add(std::size_t offset, std::size_t removed, std::string inserted);
    // Adds a plan for a later part of the same text, with its selections.
    void append(const EditPlan& later);
    bool empty() const { return parts_.empty(); }
    // The edits point into this plan.
    std::vector<Edit> edits() const;

    Selections after; // where the selections are then

    // Where a place in the text is after the edits. Text that is added at the place itself
    // goes after it, or before it.
    std::size_t place(std::size_t offset, bool after_insertion) const;
    Selections moved(const Selections& selections) const;

private:
    struct Part {
        std::size_t offset;
        std::size_t removed;
        std::string inserted;
    };
    std::vector<Part> parts_;
};

// Tab: goes to the next level, or indents the lines of a selection with a whole line.
EditPlan indent(const Text& text, const Selections& selections, Indentation indentation);
EditPlan shift_lines(const Text& text, const Selections& selections, Indentation indentation,
                     bool right);
// Nothing if the language has no comments.
EditPlan toggle_comment(const Text& text, const Selections& selections, const Language& language);
// Return: the new line starts like this one, and is one level deeper after an open bracket.
EditPlan new_line(const Text& text, const Selections& selections, Indentation indentation,
                  const Language& language);

} // namespace ord
