// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/edit_commands.h"

#include <algorithm>
#include <limits>
#include <optional>

namespace ord {
namespace {

constexpr std::size_t longest_leading_space = 4096;

std::string leading_space(const Text& text, std::size_t line) {
    const std::size_t begin = text.line_start(line);
    std::string start =
        text.substr(begin, std::min(text.line_end(line) - begin, longest_leading_space));
    start.resize(std::min(start.find_first_not_of(" \t"), start.size()));
    return start;
}

// The number of columns, with tab stops.
std::size_t columns(std::string_view text, std::size_t tab_width) {
    std::size_t column = 0;
    for (const char c : text) {
        if (c == '\t') {
            column += tab_width - (column % tab_width);
        } else if ((static_cast<unsigned char>(c) & 0xC0U) != 0x80U) {
            ++column;
        }
    }
    return column;
}

struct Lines {
    std::size_t first;
    std::size_t last;
};

// A selection that ends at the start of a line does not have this line.
Lines lines_of(const Text& text, const Selection& selection) {
    const std::size_t first = text.line_of(selection.begin());
    std::size_t last = text.line_of(selection.end());
    if (last > first && text.line_start(last) == selection.end()) {
        --last;
    }
    return {.first = first, .last = last};
}

// Each line that a selection touches, once.
std::vector<std::size_t> all_lines(const Text& text, const Selections& selections) {
    std::vector<std::size_t> lines;
    for (const Selection& selection : selections) {
        const auto [first, last] = lines_of(text, selection);
        for (std::size_t line = lines.empty() ? first : std::max(first, lines.back() + 1);
             line <= last; ++line) {
            lines.push_back(line);
        }
    }
    return lines;
}

std::string one_level(Indentation indentation) {
    return indentation.tabs ? "\t" : std::string(static_cast<std::size_t>(indentation.width), ' ');
}

std::string with_space(std::string_view mark) {
    std::string result(mark);
    result.push_back(' ');
    return result;
}

EditPlan toggle_line_comment(const Text& text, const std::vector<std::size_t>& lines,
                             std::string_view mark) {
    bool all = true;
    std::size_t left = std::numeric_limits<std::size_t>::max();
    std::vector<std::pair<std::size_t, std::size_t>> starts; // of lines with text, and the space
    for (const std::size_t line : lines) {
        const std::size_t space = leading_space(text, line).size();
        const std::size_t begin = text.line_start(line);
        if (begin + space == text.line_end(line) && lines.size() > 1) {
            continue; // an empty line
        }
        starts.emplace_back(begin, space);
        left = std::min(left, space);
        all = all && text.substr(begin + space, mark.size()) == mark;
    }
    EditPlan plan;
    for (const auto& [begin, space] : starts) {
        if (all) {
            const std::size_t after = begin + space + mark.size();
            const bool space_after = text.substr(after, 1) == " ";
            plan.add(begin + space, mark.size() + (space_after ? 1 : 0), {});
        } else { // all marks in one column
            plan.add(begin + left, 0, with_space(mark));
        }
    }
    return plan;
}

EditPlan toggle_enclosed_comment(const Text& text, const std::vector<std::size_t>& lines,
                                 std::string_view open, std::string_view close) {
    struct Part {
        std::size_t begin;
        std::size_t end;
    };
    std::vector<Part> parts;
    bool all = true;
    for (const std::size_t line : lines) {
        const std::size_t begin = text.line_start(line) + leading_space(text, line).size();
        const std::size_t end = text.line_end(line);
        if (begin == end && lines.size() > 1) {
            continue;
        }
        parts.push_back({.begin = begin, .end = end});
        all = all && end - begin >= open.size() + close.size() &&
              text.substr(begin, open.size()) == open &&
              text.substr(end - close.size(), close.size()) == close;
    }
    EditPlan plan;
    for (const auto& [begin, end] : parts) {
        if (!all) {
            plan.add(begin, 0, with_space(open));
            plan.add(end, 0, std::string(1, ' ').append(close));
            continue;
        }
        const std::size_t inner_begin = begin + open.size();
        const std::size_t inner_end = end - close.size();
        const bool space_before = inner_begin < inner_end && text.substr(inner_begin, 1) == " ";
        const bool space_after = inner_begin + (space_before ? 1 : 0) < inner_end &&
                                 text.substr(inner_end - 1, 1) == " ";
        plan.add(begin, open.size() + (space_before ? 1 : 0), {});
        plan.add(inner_end - (space_after ? 1 : 0), close.size() + (space_after ? 1 : 0), {});
    }
    return plan;
}

} // namespace

// ---------------------------------------------------------------- plan

void EditPlan::add(std::size_t offset, std::size_t removed, std::string inserted) {
    if (removed > 0 || !inserted.empty()) {
        parts_.push_back({.offset = offset, .removed = removed, .inserted = std::move(inserted)});
    }
}

void EditPlan::append(const EditPlan& later) {
    std::size_t added = 0;
    std::size_t removed = 0;
    for (const Part& part : parts_) {
        added += part.inserted.size();
        removed += part.removed;
    }
    parts_.insert(parts_.end(), later.parts_.begin(), later.parts_.end());
    for (const Selection& selection : later.after) {
        after.push_back({.anchor = selection.anchor + added - removed,
                         .caret = selection.caret + added - removed});
    }
}

std::vector<Edit> EditPlan::edits() const {
    std::vector<Edit> all;
    all.reserve(parts_.size());
    for (const Part& part : parts_) {
        all.push_back({.offset = part.offset, .removed = part.removed, .inserted = part.inserted});
    }
    return all;
}

std::size_t EditPlan::place(std::size_t offset, bool after_insertion) const {
    std::size_t added = 0;
    std::size_t taken = 0;
    for (const Part& part : parts_) {
        if (part.offset > offset || (part.offset == offset && !after_insertion)) {
            break;
        }
        if (offset < part.offset + part.removed) { // inside of what goes away
            return part.offset + added - taken + (after_insertion ? part.inserted.size() : 0);
        }
        added += part.inserted.size();
        taken += part.removed;
    }
    return offset + added - taken;
}

// A caret moves with the text after it. A selection does not grow over what is added before it
// on the same line, except at its start: a whole line stays a whole line.
Selections EditPlan::moved(const Selections& selections) const {
    Selections result;
    result.reserve(selections.size());
    for (const Selection& selection : selections) {
        if (selection.empty()) {
            const std::size_t at = place(selection.caret, true);
            result.push_back({.anchor = at, .caret = at});
            continue;
        }
        const std::size_t begin = place(selection.begin(), false);
        const std::size_t end = place(selection.end(), false);
        const bool forward = selection.caret > selection.anchor;
        result.push_back({.anchor = forward ? begin : end, .caret = forward ? end : begin});
    }
    return result;
}

// ---------------------------------------------------------------- commands

EditPlan indent(const Text& text, const Selections& selections, Indentation indentation) {
    const bool whole_line = std::ranges::any_of(selections, [&](const Selection& selection) {
        const auto [first, last] = lines_of(text, selection);
        return !selection.empty() &&
               (last > first || (selection.begin() == text.line_start(first) &&
                                 selection.end() >= text.line_end(first)));
    });
    if (whole_line) {
        return shift_lines(text, selections, indentation, true);
    }
    EditPlan plan;
    const auto width = static_cast<std::size_t>(indentation.width);
    for (const Selection& selection : selections) {
        std::string added = "\t";
        if (!indentation.tabs) {
            const std::size_t begin = text.line_start(text.line_of(selection.begin()));
            const std::size_t column =
                selection.begin() - begin > longest_leading_space
                    ? 0
                    : columns(text.substr(begin, selection.begin() - begin), width);
            added = std::string(width - (column % width), ' ');
        }
        plan.add(selection.begin(), selection.end() - selection.begin(), std::move(added));
    }
    for (const Selection& selection : selections) {
        const std::size_t at = plan.place(selection.end(), true);
        plan.after.push_back({.anchor = at, .caret = at});
    }
    return plan;
}

EditPlan shift_lines(const Text& text, const Selections& selections, Indentation indentation,
                     bool right) {
    EditPlan plan;
    const std::vector<std::size_t> lines = all_lines(text, selections);
    for (const std::size_t line : lines) {
        const std::size_t begin = text.line_start(line);
        if (right) {
            if (begin < text.line_end(line) || lines.size() == 1) {
                plan.add(begin, 0, one_level(indentation));
            }
            continue;
        }
        const std::string space = leading_space(text, line);
        const std::size_t spaces = std::min(space.find('\t'), space.size());
        const auto width = static_cast<std::size_t>(indentation.width);
        // One tab, also after some spaces that do not reach the next level.
        plan.add(begin,
                 spaces < width && spaces < space.size() ? spaces + 1 : std::min(spaces, width),
                 {});
    }
    plan.after = plan.moved(selections);
    return plan;
}

EditPlan toggle_comment(const Text& text, const Selections& selections, const Language& language) {
    const std::vector<std::size_t> lines = all_lines(text, selections);
    EditPlan plan;
    if (!language.line_comment.empty()) {
        plan = toggle_line_comment(text, lines, language.line_comment);
    } else if (!language.comment_begin.empty()) {
        plan = toggle_enclosed_comment(text, lines, language.comment_begin, language.comment_end);
    }
    plan.after = plan.moved(selections);
    return plan;
}

EditPlan new_line(const Text& text, const Selections& selections, Indentation indentation,
                  const Language& language) {
    const bool has_blocks = language.id != "text" && language.id != "markdown" &&
                            language.id != "csv" && language.id != "log" && language.id != "mail";
    const bool colon_opens = language.id == "python" || language.id == "yaml" ||
                             language.id == "starlark" || language.id == "nix";
    EditPlan plan;
    std::vector<std::size_t> back; // from the end of the new text to the caret
    for (const Selection& selection : selections) {
        const std::size_t line = text.line_of(selection.begin());
        std::string space = leading_space(text, line);
        // In the space at the start of a line, the rest of the space moves down already.
        space.resize(std::min(space.size(), selection.begin() - text.line_start(line)));
        std::string added = std::string("\n").append(space);
        std::size_t behind = 0;
        if (has_blocks && selection.begin() > text.line_start(line)) {
            const char before = text.substr(selection.begin() - 1, 1).front();
            const std::string next = text.substr(selection.end(), 1);
            const char after = next.empty() ? '\n' : next.front();
            const bool opens = before == '{' || before == '[' || before == '(';
            if (opens || (colon_opens && before == ':')) {
                added += one_level(indentation);
            }
            if ((before == '{' && after == '}') || (before == '[' && after == ']') ||
                (before == '(' && after == ')')) {
                added +=
                    std::string("\n").append(space); // the closing bracket gets a line of its own
                behind = 1 + space.size();
            }
        }
        back.push_back(behind);
        plan.add(selection.begin(), selection.end() - selection.begin(), std::move(added));
    }
    for (std::size_t i = 0; i < selections.size(); ++i) {
        const std::size_t at = plan.place(selections[i].end(), true) - back[i];
        plan.after.push_back({.anchor = at, .caret = at});
    }
    return plan;
}

} // namespace ord
