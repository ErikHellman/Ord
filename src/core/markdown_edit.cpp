// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/markdown_edit.h"

#include <algorithm>
#include <array>
#include <charconv>

namespace ord::markdown {
namespace {

constexpr std::size_t searched_for_code = 262'144;
constexpr std::size_t longest_start = 1024; // of a line, with its marks
constexpr std::size_t searched_lines = 1000;

bool is_space(char c) {
    return c == ' ' || c == '\t';
}
bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

// The marks at the start of a line: "> ", then "  ", then "- ", then "[x] ".
struct Item {
    std::string quote; // with all > and the space after them
    std::string space;
    std::string marker; // empty: only a quote, or nothing
    std::string gap;    // the space after the marker
    bool task = false;
    std::size_t line = 0;
    std::size_t begin = 0;   // of the line
    std::size_t content = 0; // where the text of the item begins
    bool blank = false;      // no text

    std::size_t inner_width() const { return space.size() + marker.size() + 1; }
    bool numbered() const { return !marker.empty() && is_digit(marker.front()); }
    int number() const {
        int value = 0;
        std::from_chars(marker.data(), marker.data() + marker.size(), value);
        return value;
    }
};

Item read_item(const Text& text, std::size_t line) {
    Item item;
    item.line = line;
    item.begin = text.line_start(line);
    const std::size_t end = text.line_end(line);
    const std::string start = text.substr(item.begin, std::min(end - item.begin, longest_start));
    std::size_t at = 0;
    while (true) {
        std::size_t mark = at;
        while (mark < start.size() && mark - at < 4 && start[mark] == ' ') {
            ++mark;
        }
        if (mark - at > 3 || mark >= start.size() || start[mark] != '>') {
            break;
        }
        at = mark + 1;
        at += at < start.size() && start[at] == ' ' ? 1U : 0U;
    }
    item.quote = start.substr(0, at);
    const std::size_t space = at;
    while (at < start.size() && is_space(start[at])) {
        ++at;
    }
    const std::size_t marker = at;
    if (at < start.size() && std::string_view("-*+").contains(start[at])) {
        ++at;
    } else {
        while (at < start.size() && is_digit(start[at]) && at - marker < 9) {
            ++at;
        }
        const bool closed =
            at > marker && at < start.size() && (start[at] == '.' || start[at] == ')');
        at = closed ? at + 1 : marker;
    }
    if (at > marker && (at == start.size() || is_space(start[at]))) {
        item.space = start.substr(space, marker - space);
        item.marker = start.substr(marker, at - marker);
        const std::size_t gap = at;
        while (at < start.size() && is_space(start[at])) {
            ++at;
        }
        item.gap = start.substr(gap, at - gap);
        const std::string_view box = std::string_view(start).substr(at);
        if (box.size() >= 3 && box[0] == '[' && std::string_view(" xX").contains(box[1]) &&
            box[2] == ']' && (box.size() == 3 || is_space(box[3]))) {
            item.task = true;
            at += box.size() == 3 ? 3U : 4U;
        }
    } else {
        at = item.quote.size();
    }
    // --- and * * * are lines, not items
    std::string marks = start.substr(std::min(marker, start.size()));
    std::erase_if(marks, is_space);
    if (marks.size() >= 3 && std::string_view("-*").contains(marks[0]) &&
        marks.find_first_not_of(marks[0]) == std::string::npos) {
        item.marker.clear();
        item.task = false;
        at = item.quote.size();
    }
    item.content = item.begin + at;
    item.blank = start.find_first_not_of(" \t", at) == std::string::npos &&
                 end - item.begin <= longest_start;
    return item;
}

bool in_code_block(const Text& text, std::size_t line) {
    if (text.line_start(line) > searched_for_code) {
        return false;
    }
    char fence = 0;
    std::size_t length = 0;
    for (std::size_t i = 0; i < line; ++i) {
        const Item item = read_item(text, i);
        std::string start =
            text.substr(item.content, std::min(text.line_end(i) - item.content, longest_start));
        start.erase(0, std::min(start.find_first_not_of(" \t"), start.size()));
        if (start.empty() || (start[0] != '`' && start[0] != '~')) {
            continue;
        }
        const std::size_t marks = std::min(start.find_first_not_of(start[0]), start.size());
        if (fence == 0 && marks >= 3) {
            fence = start[0];
            length = marks;
        } else if (start[0] == fence && marks >= length &&
                   start.find_first_not_of(" \t", marks) == std::string::npos) {
            fence = 0;
        }
    }
    return fence != 0;
}

// The next item above that is not deeper than `width`, in the same quote.
std::optional<Item> item_above(const Text& text, const Item& below, std::size_t width) {
    const std::size_t last = below.line > searched_lines ? below.line - searched_lines : 0;
    for (std::size_t line = below.line; line-- > last;) {
        Item item = read_item(text, line);
        if (item.quote != below.quote) {
            return std::nullopt;
        }
        if (!item.marker.empty() && item.space.size() <= width) {
            return item;
        }
        const std::string content =
            text.substr(item.content, std::min(text.line_end(line) - item.content, longest_start));
        const std::size_t indent = content.find_first_not_of(" \t");
        if (item.marker.empty() && indent == 0) {
            return std::nullopt; // a paragraph ends the list
        }
    }
    return std::nullopt;
}

std::string marker_after(const Text& text, const Item& item) {
    if (!item.numbered()) {
        return item.marker;
    }
    const std::optional<Item> before = item_above(text, item, item.space.size());
    const bool same = before && before->numbered() && before->space == item.space &&
                      before->number() == item.number();
    return std::to_string(item.number() + (same ? 0 : 1)) + item.marker.back();
}

std::string start_after(const Text& text, const Item& item) {
    std::string start = item.quote + item.space + marker_after(text, item);
    start += item.gap.empty() ? " " : item.gap;
    start += item.task ? "[ ] " : "";
    return start;
}

// The item one level out, or nothing on the first level.
std::optional<Item> parent_of(const Text& text, const Item& item) {
    return item.space.empty() ? std::nullopt : item_above(text, item, item.space.size() - 1);
}

EditPlan replace_line(const Text& text, const Item& item, std::string start) {
    EditPlan plan;
    const std::size_t caret = item.begin + start.size();
    plan.add(item.begin, text.line_end(item.line) - item.begin, std::move(start));
    plan.after = {{.anchor = caret, .caret = caret}};
    return plan;
}

EditPlan next_line(const Text& text, const Selection& selection, const Item& item) {
    EditPlan plan;
    const std::string start =
        std::string("\n").append(item.marker.empty() ? item.quote : start_after(text, item));
    // The text that moves to the new item begins without space.
    std::size_t end = selection.end();
    const std::size_t line_end = text.line_end(text.line_of(end));
    while (end < line_end && is_space(text.substr(end, 1).front())) {
        ++end;
    }
    const std::size_t caret = selection.begin() + start.size();
    plan.add(selection.begin(), end - selection.begin(), start);
    plan.after = {{.anchor = caret, .caret = caret}};
    return plan;
}

// Joins the plan of each selection. `plan_of` gives nothing where its key has no special effect,
// and `usual` is what happens there.
template <typename PlanOf, typename Usual>
std::optional<EditPlan> for_each(const Selections& selections, PlanOf plan_of, Usual usual) {
    EditPlan all;
    bool special = false;
    std::size_t done = 0; // end of the last edit
    for (const Selection& selection : selections) {
        std::optional<EditPlan> plan = plan_of(selection);
        special = special || plan;
        if (!plan) {
            plan = usual(selection);
        }
        const std::vector<Edit> edits = plan->edits();
        if (!edits.empty() && edits.front().offset < done) {
            continue; // another caret on the same line did it
        }
        done = edits.empty() ? done : edits.back().offset + edits.back().removed;
        all.append(*plan);
    }
    return special ? std::optional(std::move(all)) : std::nullopt;
}

EditPlan nothing(const Selection& selection) {
    EditPlan plan;
    plan.after = {selection};
    return plan;
}

bool is_address(std::string_view text) {
    const bool known =
        std::ranges::any_of(std::array{std::string_view("http://"), std::string_view("https://"),
                                       std::string_view("mailto:"), std::string_view("ftp://")},
                            [&](std::string_view start) {
                                return text.starts_with(start) && text.size() > start.size();
                            });
    return known && text.find_first_of(" \t\n\r<>\"") == std::string_view::npos;
}

} // namespace

std::optional<EditPlan> new_line(const Text& text, const Selections& selections,
                                 Indentation indentation, const Language& language) {
    return for_each(
        selections,
        [&](const Selection& selection) -> std::optional<EditPlan> {
            const Item item = read_item(text, text.line_of(selection.begin()));
            if ((item.marker.empty() && item.quote.empty()) || selection.begin() < item.content ||
                in_code_block(text, item.line)) {
                return std::nullopt;
            }
            if (!item.blank || selection.end() > text.line_end(item.line)) {
                return next_line(text, selection, item);
            }
            if (item.marker.empty()) {
                return replace_line(text, item, {}); // the end of the quote
            }
            const std::optional<Item> parent = parent_of(text, item);
            return replace_line(text, item, parent ? start_after(text, *parent) : item.quote);
        },
        [&](const Selection& selection) {
            return ord::new_line(text, {selection}, indentation, language);
        });
}

std::optional<EditPlan> nest(const Text& text, const Selections& selections, bool deeper) {
    if (!std::ranges::all_of(selections, &Selection::empty)) {
        return std::nullopt;
    }
    return for_each(
        selections,
        [&](const Selection& selection) -> std::optional<EditPlan> {
            Item item = read_item(text, text.line_of(selection.caret));
            if (item.marker.empty() || !item.blank || selection.caret < item.content ||
                in_code_block(text, item.line)) {
                return std::nullopt;
            }
            if (!deeper) {
                const std::optional<Item> parent = parent_of(text, item);
                return parent ? replace_line(text, item, start_after(text, *parent))
                              : nothing(selection);
            }
            const std::optional<Item> above = item_above(text, item, item.space.size());
            if (!above || above->inner_width() <= item.space.size()) {
                return nothing(selection); // it is the first one in the item above
            }
            // An item that is nested there already gives the marker.
            const std::optional<Item> last = item_above(text, item, longest_start);
            if (last && last->space.size() > above->space.size()) {
                std::optional<Item> first_level = last;
                while (const auto outer = parent_of(text, *first_level)) {
                    if (outer->line == above->line) {
                        break;
                    }
                    first_level = outer;
                }
                return replace_line(text, item, start_after(text, *first_level));
            }
            item.space = std::string(above->inner_width(), ' ');
            if (item.numbered()) {
                item.marker = std::string("1") + item.marker.back();
            }
            return replace_line(text, item,
                                item.quote + item.space + item.marker +
                                    (item.gap.empty() ? " " : item.gap) +
                                    (item.task ? "[ ] " : ""));
        },
        nothing);
}

std::optional<EditPlan> remove_marker(const Text& text, const Selections& selections) {
    const auto at_marker = [&](const Selection& selection) -> std::optional<Item> {
        const Item item = read_item(text, text.line_of(selection.caret));
        const bool here = selection.empty() && selection.caret == item.content &&
                          item.content > item.begin && !in_code_block(text, item.line);
        return here ? std::optional(item) : std::nullopt;
    };
    // The key does one thing for all carets.
    if (!std::ranges::all_of(selections,
                             [&](const Selection& one) { return at_marker(one).has_value(); })) {
        return std::nullopt;
    }
    return for_each(
        selections,
        [&](const Selection& selection) -> std::optional<EditPlan> {
            const Item item = *at_marker(selection);
            // Without a marker, the last > goes.
            const std::size_t begin =
                item.begin + (item.marker.empty() ? item.quote.find_last_of('>')
                                                  : item.quote.size() + item.space.size());
            EditPlan plan;
            plan.add(begin, selection.caret - begin, {});
            plan.after = {{.anchor = begin, .caret = begin}};
            return plan;
        },
        nothing);
}

std::optional<EditPlan> paste_link(const Text& text, const Selections& selections,
                                   std::string_view pasted) {
    const auto usable = [&](const Selection& selection) {
        const std::size_t line = text.line_of(selection.begin());
        return !selection.empty() && selection.end() <= text.line_end(line) &&
               !in_code_block(text, line);
    };
    if (!is_address(pasted) || !std::ranges::all_of(selections, usable)) {
        return std::nullopt;
    }
    return for_each(
        selections,
        [&](const Selection& selection) -> std::optional<EditPlan> {
            const std::string selected =
                text.substr(selection.begin(), selection.end() - selection.begin());
            const std::string link =
                is_address(selected)
                    ? std::string(pasted)
                    : std::string("[").append(selected).append("](").append(pasted).append(")");
            const std::size_t caret = selection.begin() + link.size();
            EditPlan plan;
            plan.add(selection.begin(), selected.size(), link);
            plan.after = {{.anchor = caret, .caret = caret}};
            return plan;
        },
        nothing);
}

} // namespace ord::markdown
