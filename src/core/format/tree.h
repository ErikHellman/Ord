// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// What the formatters have in common. Only for them.
#pragma once

#include "core/format/format.h"

#include <vector>

namespace ord::format {

inline constexpr int deepest = 200;

[[noreturn]] void stop(const char* message, std::optional<std::size_t> offset = {});

struct Comment {
    std::string_view text;
    int lines_before = 0; // line breaks between this and what is before it
    bool to_line_end = false;
    std::size_t column = 0;
};
struct Trivia {
    std::vector<Comment> comments;
    int lines_after = 0; // line breaks before the next token
    // Takes the comments that are on the line of the token before them.
    std::vector<Comment> take_same_line();
    int lines() const { return comments.empty() ? lines_after : comments.front().lines_before; }
};

struct Item;
// A value of JSON or TOML, or a flow value of YAML.
struct Value {
    enum class Kind : std::uint8_t { Token, List, Object };
    Kind kind = Kind::Token;
    std::string_view prefix; // anchors and tags of YAML
    std::string token;
    bool number = false;
    std::vector<Item> items;
    std::vector<Comment> rest;       // before the closing bracket
    bool starts_line = false;        // the first item is on another line than the bracket
    bool comma = false;              // after the last item
    std::optional<std::size_t> flat; // the width on one line, if that is possible
};
struct Item {
    std::vector<Comment> before;
    int lines_before = 0; // of the key itself
    bool has_key = false;
    std::string key;
    std::vector<Comment> between; // after the colon
    Value value;
    std::vector<Comment> after;
};

struct Style {
    enum class Comma : std::uint8_t { Never, Always, Keep };
    std::string_view colon = ": ";
    Comma comma = Comma::Never;
    bool objects_break = false; // always
    bool objects_stay = false;  // on one line, if no comment is in them
    bool keeps_breaks = false;  // an object with its first item on a new line breaks
    bool fills_numbers = false;
    bool breaks_nested = false; // a list of objects or lists with more than one item
};

// The text that is written.
class Page {
public:
    explicit Page(const FormatRules& rules);

    void add(std::string_view text);
    // A new line, after an empty one if `blank`
    void line(std::string_view indent, bool blank = false);
    std::size_t column() const { return column_; }
    std::size_t width() const { return width_; }
    const std::string& step() const { return step_; }
    std::string take() { return std::move(text_); }
    bool empty() const { return text_.empty(); }

private:
    std::string text_;
    std::string base_;
    std::string step_; // one level
    std::size_t tab_;
    std::size_t width_;
    std::size_t column_ = 0;
};
std::size_t characters(std::string_view text);

class TreeWriter {
public:
    TreeWriter(Page& page, const FormatRules& rules, Style style)
        : page_(page), rules_(rules), style_(style) {}

    // `behind` characters come after it on the line.
    void write(Value& value, const std::string& indent, std::size_t behind = 0);
    void comments(const std::vector<Comment>& comments); // at the end of a line

private:
    void measure(Value& value);
    void put(const Value& value, const std::string& indent, std::size_t behind);
    void flat(const Value& value);
    void item(const Item& item, const std::string& indent, std::size_t behind);
    bool items(const Value& value, const std::string& indent); // true after a line comment

    Page& page_;
    const FormatRules& rules_;
    Style style_;
};

// Where a reader is.
class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}

protected:
    bool done() const { return at_ >= text_.size(); }
    char peek(std::size_t ahead = 0) const {
        return at_ + ahead < text_.size() ? text_[at_ + ahead] : '\0';
    }
    std::string_view rest() const { return text_.substr(at_); }
    bool starts(std::string_view what) const { return rest().starts_with(what); }

    std::string_view text_;
    std::size_t at_ = 0;
};

// The values of a text of JSON or TOML
struct Root {
    Trivia before;
    std::optional<Value> value;
    std::vector<Comment> after;
};
Root read_json(std::string_view text, bool lenient);

std::string format_json(std::string_view text, const FormatRules& rules, bool lenient);
std::string format_toml(std::string_view text, const FormatRules& rules);
std::string format_xml(std::string_view text, const FormatRules& rules);
std::string format_yaml(std::string_view text, const FormatRules& rules);

} // namespace ord::format
