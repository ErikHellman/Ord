// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/format/tree.h"

#include "core/format/problem.h"

#include <algorithm>

namespace ord::format {

void stop(const char* message, std::optional<std::size_t> offset) {
    // Only for a jump out of the recursion. It never leaves format_text().
    // NOLINTNEXTLINE(bugprone-std-exception-baseclass)
    throw Stop{FormatProblem{.message = message, .offset = offset}};
}

std::size_t characters(std::string_view text) {
    return static_cast<std::size_t>(std::ranges::count_if(
        text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; }));
}

std::vector<Comment> Trivia::take_same_line() {
    const auto other = std::ranges::find_if(
        comments, [](const Comment& comment) { return comment.lines_before > 0; });
    std::vector<Comment> same(comments.begin(), other);
    comments.erase(comments.begin(), other);
    return same;
}

// ---------------------------------------------------------------- page

Page::Page(const FormatRules& rules)
    : base_(rules.base),
      step_(rules.indentation.tabs
                ? std::string("\t")
                : std::string(static_cast<std::size_t>(rules.indentation.width), ' ')),
      tab_(static_cast<std::size_t>(rules.indentation.width)),
      width_(static_cast<std::size_t>(std::max(rules.width, 1))), column_(rules.base.size()) {}

void Page::add(std::string_view text) {
    text_ += text;
    if (const std::size_t end = text.rfind('\n'); end != std::string_view::npos) {
        column_ = 0;
        text.remove_prefix(end + 1);
    }
    column_ +=
        characters(text) + (static_cast<std::size_t>(std::ranges::count(text, '\t')) * (tab_ - 1));
}

void Page::line(std::string_view indent, bool blank) {
    add(blank ? "\n\n" : "\n");
    add(base_);
    add(indent);
}

// ---------------------------------------------------------------- tree

void TreeWriter::write(Value& value, const std::string& indent, std::size_t behind) {
    measure(value);
    put(value, indent, behind);
}

void TreeWriter::comments(const std::vector<Comment>& comments) {
    for (const Comment& comment : comments) {
        page_.add(" ");
        page_.add(comment.text);
    }
}

void TreeWriter::measure(Value& value) {
    std::size_t width = value.prefix.empty() ? 0 : characters(value.prefix) + 1;
    if (value.kind == Value::Kind::Token) {
        if (!value.token.contains('\n')) {
            value.flat = width + characters(value.token);
        }
        return;
    }
    const bool object = value.kind == Value::Kind::Object;
    bool possible = value.rest.empty();
    width += 2 + (object && rules_.bracket_spacing && !value.items.empty() ? 2 : 0) +
             (value.items.empty() ? 0 : 2 * (value.items.size() - 1));
    for (Item& item : value.items) {
        measure(item.value);
        possible = possible && item.value.flat && item.before.empty() && item.between.empty() &&
                   item.after.empty() && !item.key.contains('\n');
        width += item.value.flat.value_or(0) +
                 (item.has_key ? characters(item.key) + style_.colon.size() : 0);
    }
    if (object && !value.items.empty() &&
        (style_.objects_break || (style_.keeps_breaks && value.starts_line))) {
        possible = false;
    }
    if (!object && style_.breaks_nested && value.items.size() > 1) {
        const Value::Kind kind = value.items.front().value.kind;
        if (kind != Value::Kind::Token && std::ranges::all_of(value.items, [&](const Item& item) {
                return item.value.kind == kind && item.value.items.size() > 1;
            })) {
            possible = false;
        }
    }
    if (possible) {
        value.flat = width;
    }
}

void TreeWriter::flat(const Value& value) {
    if (!value.prefix.empty()) {
        page_.add(value.prefix);
        page_.add(" ");
    }
    if (value.kind == Value::Kind::Token) {
        page_.add(value.token);
        return;
    }
    const bool object = value.kind == Value::Kind::Object;
    const std::string_view space =
        object && rules_.bracket_spacing && !value.items.empty() ? " " : "";
    page_.add(object ? "{" : "[");
    page_.add(space);
    bool first = true;
    for (const Item& item : value.items) {
        if (!first) {
            page_.add(", ");
        }
        first = false;
        if (item.has_key) {
            page_.add(item.key);
            page_.add(style_.colon);
        }
        flat(item.value);
    }
    page_.add(space);
    page_.add(object ? "}" : "]");
}

void TreeWriter::item(const Item& item, const std::string& indent, std::size_t behind) {
    if (item.has_key) {
        page_.add(item.key);
        const bool nothing = item.value.kind == Value::Kind::Token && item.value.token.empty() &&
                             item.value.prefix.empty();
        page_.add(nothing ? style_.colon.substr(0, style_.colon.size() - 1) : style_.colon);
        for (const Comment& comment : item.between) {
            page_.add(comment.text);
            if (comment.to_line_end) {
                page_.line(indent + page_.step());
            } else {
                page_.add(" ");
            }
        }
    }
    put(item.value, indent, behind);
}

bool TreeWriter::items(const Value& value, const std::string& indent) {
    const std::string inner = indent + page_.step();
    const bool numbers = style_.fills_numbers && value.items.size() > 1 &&
                         std::ranges::all_of(value.items, [](const Item& item) {
                             return item.value.number && item.before.empty() && item.after.empty();
                         });
    const bool comma =
        style_.comma == Style::Comma::Always || (style_.comma == Style::Comma::Keep && value.comma);
    bool first = true;
    for (std::size_t i = 0; i < value.items.size(); ++i) {
        const Item& one = value.items[i];
        const bool last = i + 1 == value.items.size();
        const std::size_t behind = last && !comma ? 0 : 1;
        if (numbers && !first && one.lines_before < 2 &&
            page_.column() + 1 + one.value.flat.value_or(0) + behind <= page_.width()) {
            page_.add(" ");
        } else {
            bool new_line = true;
            for (const Comment& comment : one.before) {
                if (new_line || comment.lines_before > 0) {
                    page_.line(inner, !first && comment.lines_before > 1);
                } else {
                    page_.add(" ");
                }
                first = false;
                page_.add(comment.text);
                new_line = comment.to_line_end;
            }
            if (new_line || one.lines_before > 0) {
                page_.line(inner, !first && one.lines_before > 1);
            } else {
                page_.add(" ");
            }
        }
        first = false;
        item(one, inner, behind);
        if (behind > 0) {
            page_.add(",");
        }
        comments(one.after);
    }
    for (const Comment& comment : value.rest) {
        page_.line(inner, !first && comment.lines_before > 1);
        first = false;
        page_.add(comment.text);
    }
    return true;
}

void TreeWriter::put(const Value& value, const std::string& indent, std::size_t behind) {
    if (value.flat &&
        (page_.column() + *value.flat + behind <= page_.width() || value.items.empty())) {
        flat(value);
        return;
    }
    if (!value.prefix.empty()) {
        page_.add(value.prefix);
        page_.add(" ");
    }
    if (value.kind == Value::Kind::Token) {
        page_.add(value.token);
        return;
    }
    const bool object = value.kind == Value::Kind::Object;
    if (object && style_.objects_stay && value.rest.empty() &&
        std::ranges::all_of(value.items, [](const Item& item) {
            return item.before.empty() && item.between.empty() && item.after.empty();
        })) {
        page_.add(rules_.bracket_spacing ? "{ " : "{");
        bool first = true;
        for (const Item& one : value.items) {
            if (!first) {
                page_.add(", ");
            }
            first = false;
            item(one, indent, 1);
        }
        page_.add(rules_.bracket_spacing ? " }" : "}");
        return;
    }
    page_.add(object ? "{" : "[");
    items(value, indent);
    page_.line(indent);
    page_.add(object ? "}" : "]");
}

} // namespace ord::format
