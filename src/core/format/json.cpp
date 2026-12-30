// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/format/tree.h"

#include <algorithm>

namespace ord::format {
namespace {

bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

// A number of plain JSON
bool is_number(std::string_view token) {
    std::size_t i = token.starts_with('-') ? 1 : 0;
    const auto digits = [&] {
        const std::size_t begin = i;
        while (i < token.size() && is_digit(token[i])) {
            ++i;
        }
        return i - begin;
    };
    const bool zero = i < token.size() && token[i] == '0';
    if (const std::size_t count = digits(); count == 0 || (zero && count > 1)) {
        return false;
    }
    if (i < token.size() && token[i] == '.') {
        ++i;
        if (digits() == 0) {
            return false;
        }
    }
    if (i < token.size() && (token[i] == 'e' || token[i] == 'E')) {
        ++i;
        if (i < token.size() && (token[i] == '+' || token[i] == '-')) {
            ++i;
        }
        if (digits() == 0) {
            return false;
        }
    }
    return i == token.size();
}

class JsonReader : Reader {
public:
    JsonReader(std::string_view text, bool lenient) : Reader(text), lenient_(lenient) {}

    Root read() {
        Root root{.before = trivia(), .value = {}, .after = {}};
        if (done()) {
            return root;
        }
        root.value = value(0);
        root.after = trivia().comments;
        if (!done()) {
            const bool again = text_[at_] == '{' || text_[at_] == '[' || text_[at_] == '"';
            stop(again ? "This text has more than one JSON value, one after another"
                       : "Nothing can come after the end of the value",
                 at_);
        }
        return root;
    }

private:
    Trivia trivia() {
        Trivia result;
        int lines = 0;
        while (!done()) {
            const char c = peek();
            if (c == '\n') {
                ++lines;
                ++at_;
            } else if (c == ' ' || c == '\t' || c == '\r') {
                ++at_;
            } else if (starts("//") || starts("/*")) {
                const bool to_line_end = peek(1) == '/';
                std::size_t end = to_line_end ? text_.find('\n', at_) : text_.find("*/", at_ + 2);
                if (end == std::string_view::npos) {
                    if (!to_line_end) {
                        stop("The comment has no end", at_);
                    }
                    end = text_.size();
                }
                std::string_view comment = text_.substr(at_, end - at_ + (to_line_end ? 0 : 2));
                at_ += comment.size();
                while (to_line_end && (comment.back() == ' ' || comment.back() == '\t')) {
                    comment.remove_suffix(1);
                }
                result.comments.push_back(
                    {.text = comment, .lines_before = lines, .to_line_end = to_line_end});
                lines = 0;
            } else {
                break;
            }
        }
        result.lines_after = lines;
        return result;
    }

    std::string_view string() {
        const std::size_t begin = at_;
        const char quote = text_[at_++];
        while (!done() && peek() != quote) {
            if (peek() == '\\') {
                ++at_;
                if (peek() == '\n' && !lenient_) {
                    stop("The text has no end", begin);
                }
            } else if (peek() == '\n') {
                stop("The text has no end", begin);
            }
            ++at_;
        }
        if (at_ >= text_.size()) {
            stop("The text has no end", begin);
        }
        ++at_;
        return text_.substr(begin, at_ - begin);
    }
    std::string_view word() {
        const std::size_t end = text_.find_first_of(" \t\r\n,:[]{}\"'/", at_);
        const std::string_view result = text_.substr(at_, std::min(end, text_.size()) - at_);
        at_ += result.size();
        return result;
    }

    bool atString() const { return peek() == '"' || (lenient_ && peek() == '\''); }

    std::string key() {
        if (atString()) {
            return std::string(string());
        }
        const std::size_t begin = at_;
        const std::string_view name = lenient_ ? word() : std::string_view();
        if (name.empty()) {
            stop("A name in quotes must be here", begin);
        }
        return std::string(name);
    }

    Value value(int depth) {
        Value result;
        if (peek() == '{' || peek() == '[') {
            if (depth >= deepest) {
                stop("The lists in lists are too deep", at_);
            }
            readItems(result, depth);
            return result;
        }
        if (atString()) {
            result.token = string();
            return result;
        }
        const std::size_t begin = at_;
        const std::string_view token = word();
        result.number = !token.empty() && (is_digit(token.front()) || token.front() == '-' ||
                                           token.front() == '+' || token.front() == '.');
        const bool known = token == "true" || token == "false" || token == "null" ||
                           is_number(token) ||
                           (lenient_ && (token == "NaN" || token == "Infinity" || result.number));
        if (!known) {
            stop(token.empty() ? "A value must be here" : "This is not a value of JSON", begin);
        }
        result.token = token;
        return result;
    }

    void readItems(Value& result, int depth) {
        const std::size_t begin = at_;
        const bool object = text_[at_++] == '{';
        const char close = object ? '}' : ']';
        result.kind = object ? Value::Kind::Object : Value::Kind::List;
        Trivia before = trivia();
        result.starts_line = before.lines_after > 0 || before.lines() > 0;
        while (peek() != close) {
            if (done()) {
                stop(object ? "This { has no }" : "This [ has no ]", begin);
            }
            Item item{.before = std::move(before.comments), .lines_before = before.lines_after};
            if (object) {
                item.has_key = true;
                item.key = key();
                item.between = trivia().comments;
                if (peek() != ':') {
                    stop("A colon must be here", at_);
                }
                ++at_;
                std::ranges::move(trivia().comments, std::back_inserter(item.between));
            }
            item.value = value(depth + 1);
            before = trivia();
            item.after = before.take_same_line();
            result.comma = false;
            if (peek() == ',') {
                ++at_;
                result.comma = true;
                Trivia next = trivia();
                std::vector<Comment> same = next.take_same_line();
                // One in front of the next item stays there.
                const bool of_next =
                    next.comments.empty() && next.lines_after == 0 && peek() != close && !done();
                if (of_next) {
                    next.comments = std::move(same);
                } else {
                    std::ranges::move(same, std::back_inserter(item.after));
                }
                next.comments.insert(next.comments.begin(),
                                     std::make_move_iterator(before.comments.begin()),
                                     std::make_move_iterator(before.comments.end()));
                before = std::move(next);
            } else if (peek() != close && !done()) {
                stop("A comma must be here", at_);
            }
            result.items.push_back(std::move(item));
        }
        ++at_;
        result.rest = std::move(before.comments);
    }

    bool lenient_;
};

} // namespace

Root read_json(std::string_view text, bool lenient) {
    return JsonReader(text, lenient).read();
}

std::string format_json(std::string_view text, const FormatRules& rules, bool lenient) {
    Root root = read_json(text, lenient);
    Page page(rules);
    Style style;
    style.comma = !lenient               ? Style::Comma::Never
                  : !rules.prettier      ? Style::Comma::Keep
                  : rules.trailing_comma ? Style::Comma::Always
                                         : Style::Comma::Never;
    style.objects_break = !rules.prettier;
    style.keeps_breaks = rules.prettier;
    style.fills_numbers = rules.prettier;
    style.breaks_nested = rules.prettier;
    TreeWriter writer(page, rules, style);
    bool first = true;
    const auto comment = [&](const Comment& one, bool same_line) {
        if (same_line) {
            page.add(" ");
        } else if (!first) {
            page.line({}, one.lines_before > 1);
        }
        first = false;
        page.add(one.text);
    };
    for (const Comment& one : root.before.comments) {
        comment(one, false);
    }
    if (root.value) {
        if (!first) {
            page.line({}, root.before.lines_after > 1);
        }
        writer.write(*root.value, {});
        first = false;
        bool line_open = true;
        for (const Comment& one : root.after) {
            line_open = line_open && one.lines_before == 0;
            comment(one, line_open);
            line_open = line_open && !one.to_line_end;
        }
    }
    return page.take();
}

} // namespace ord::format
