// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/format/tree.h"

#include <algorithm>

namespace ord::format {
namespace {

bool is_name(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
           c == '-';
}

class TomlFormatter : Reader {
public:
    TomlFormatter(std::string_view text, const FormatRules& rules)
        : Reader(text), page_(rules), writer_(page_, rules, style(rules)) {}

    std::string run() {
        while (true) {
            Trivia before = trivia();
            for (const Comment& comment : before.comments) {
                line(comment.lines_before);
                page_.add(comment.text);
            }
            if (done()) {
                return page_.take();
            }
            line(before.lines_after);
            if (peek() == '[') {
                header();
            } else {
                page_.add(key());
                page_.add(" = ");
                if (peek() != '=') {
                    stop("An equals sign must be here", at_);
                }
                ++at_;
                spaces();
                Value read = value(0);
                spaces();
                writer_.write(read, {});
            }
            spaces();
            if (peek() == '#') {
                page_.add(" ");
                page_.add(comment());
            }
            if (!done() && peek() != '\n') {
                stop("Nothing can come after the value on this line", at_);
            }
        }
    }

private:
    static Style style(const FormatRules& rules) {
        Style style;
        style.colon = " = ";
        style.comma = rules.trailing_comma ? Style::Comma::Always : Style::Comma::Never;
        style.objects_stay = true;
        return style;
    }

    void line(int lines) {
        if (!page_.empty()) {
            page_.line({}, lines > 1);
        }
    }
    void spaces() {
        while (peek() == ' ' || peek() == '\t' || peek() == '\r') {
            ++at_;
        }
    }
    std::string_view comment() {
        const std::size_t end = std::min(text_.find('\n', at_), text_.size());
        std::string_view result = text_.substr(at_, end - at_);
        at_ = end;
        result = result.substr(0, result.find_last_not_of(" \t\r") + 1);
        return result;
    }
    Trivia trivia() {
        Trivia result;
        int lines = 0;
        for (; !done();) {
            spaces();
            if (peek() == '\n') {
                ++lines;
                ++at_;
            } else if (peek() == '#') {
                result.comments.push_back(
                    {.text = comment(), .lines_before = lines, .to_line_end = true});
                lines = 0;
            } else {
                break;
            }
        }
        result.lines_after = lines;
        return result;
    }

    std::string_view string(bool many_lines) {
        const std::size_t begin = at_;
        const char quote = peek();
        const std::string_view three = quote == '"' ? "\"\"\"" : "'''";
        const bool long_one = starts(three);
        if (long_one && !many_lines) {
            stop("A name cannot be a text of many lines", at_);
        }
        at_ += long_one ? 3 : 1;
        while (!done()) {
            if (quote == '"' && peek() == '\\') {
                at_ += 2;
            } else if (long_one && starts(three)) {
                at_ += 3;
                for (int extra = 0; extra < 2 && peek() == quote; ++extra) {
                    ++at_; // up to two quotes can be at the end of the text
                }
                return text_.substr(begin, at_ - begin);
            } else if (!long_one && peek() == quote) {
                ++at_;
                return text_.substr(begin, at_ - begin);
            } else if (!long_one && peek() == '\n') {
                break;
            } else {
                ++at_;
            }
        }
        stop("The text has no end", begin);
    }

    std::string key() {
        std::string result;
        while (true) {
            spaces();
            if (peek() == '"' || peek() == '\'') {
                result += string(false);
            } else {
                const std::size_t begin = at_;
                while (is_name(peek())) {
                    ++at_;
                }
                if (at_ == begin) {
                    stop("A name must be here", at_);
                }
                result += text_.substr(begin, at_ - begin);
            }
            spaces();
            if (peek() != '.') {
                return result;
            }
            ++at_;
            result += '.';
        }
    }

    void header() {
        const bool list = starts("[[");
        const std::string_view close = list ? "]]" : "]";
        at_ += close.size();
        page_.add(list ? "[[" : "[");
        page_.add(key());
        if (!starts(close)) {
            stop("The name of the section has no end", at_);
        }
        at_ += close.size();
        page_.add(close);
    }

    Value value(int depth) {
        Value result;
        if (peek() == '[' || peek() == '{') {
            if (depth >= deepest) {
                stop("The lists in lists are too deep", at_);
            }
            readItems(result, depth);
            return result;
        }
        if (peek() == '"' || peek() == '\'') {
            result.token = string(true);
            return result;
        }
        const std::size_t begin = at_;
        const auto word = [this] {
            while (is_name(peek()) || peek() == '+' || peek() == '.' || peek() == ':') {
                ++at_;
            }
        };
        word();
        // A date and a time can have a space between them.
        if (at_ - begin == 10 && text_[begin + 4] == '-' && peek() == ' ' && peek(1) >= '0' &&
            peek(1) <= '9') {
            ++at_;
            word();
        }
        const std::string_view token = text_.substr(begin, at_ - begin);
        if (token.empty()) {
            stop("A value must be here", begin);
        }
        const char first = token.front();
        const std::string_view name = token.substr(first == '+' || first == '-' ? 1 : 0);
        result.number = first >= '0' && first <= '9';
        if (token != "true" && token != "false" && name != "inf" && name != "nan" &&
            (name.empty() || name.front() < '0' || name.front() > '9')) {
            stop("A text must be in quotes", begin);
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
        while (peek() != close) {
            if (done()) {
                stop(object ? "This { has no }" : "This [ has no ]", begin);
            }
            Item item{.before = std::move(before.comments), .lines_before = before.lines_after};
            if (object) {
                item.has_key = true;
                item.key = key();
                if (peek() != '=') {
                    stop("An equals sign must be here", at_);
                }
                ++at_;
                item.between = trivia().comments;
            }
            item.value = value(depth + 1);
            before = trivia();
            item.after = before.take_same_line();
            if (peek() == ',') {
                ++at_;
                Trivia next = trivia();
                std::ranges::move(next.take_same_line(), std::back_inserter(item.after));
                next.comments.insert(next.comments.begin(), before.comments.begin(),
                                     before.comments.end());
                before = std::move(next);
            } else if (peek() != close && !done()) {
                stop("A comma must be here", at_);
            }
            result.items.push_back(std::move(item));
        }
        ++at_;
        result.rest = std::move(before.comments);
    }

    Page page_;
    TreeWriter writer_;
};

} // namespace

std::string format_toml(std::string_view text, const FormatRules& rules) {
    return TomlFormatter(text, rules).run();
}

} // namespace ord::format
