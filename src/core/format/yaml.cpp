// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/format/yaml.h"

#include <algorithm>
#include <utility>

namespace ord::format {
namespace {

bool is_blank(char c) {
    return c == ' ' || c == '\t' || c == '\r';
}

std::string_view without_end(std::string_view text) {
    return text.substr(0, text.find_last_not_of(" \t\r") + 1);
}

class YamlReader : Reader {
public:
    explicit YamlReader(std::string_view text) : Reader(text) {}

    std::vector<YamlDocument> read() {
        std::vector<YamlDocument> documents;
        do {
            documents.push_back(document());
        } while (!atEnd());
        return documents;
    }

private:
    // ------------------------------------------------------------ places

    // The end of the text, without the space there
    bool atEnd() {
        const std::size_t next = text_.find_first_not_of(" \t\r\n", at_);
        return next == std::string_view::npos;
    }
    std::size_t lineStart(std::size_t at) const {
        const std::size_t before = at == 0 ? std::string_view::npos : text_.rfind('\n', at - 1);
        return before == std::string_view::npos ? 0 : before + 1;
    }
    std::size_t column() const { return at_ - lineStart(at_); }
    std::size_t lineEnd() const { return std::min(text_.find('\n', at_), text_.size()); }
    bool blankAt(std::size_t at) const {
        return at >= text_.size() || is_blank(text_[at]) || text_[at] == '\n';
    }
    bool atMarker() const {
        return (starts("---") || starts("...")) && blankAt(at_ + 3) &&
               (at_ == 0 || text_[at_ - 1] == '\n');
    }
    bool atDash() const { return peek() == '-' && blankAt(at_ + 1); }
    // Nothing more in this document
    bool finished() const { return done() || atMarker(); }

    void spaces() {
        while (!done() && is_blank(peek())) {
            ++at_;
        }
    }

    Trivia trivia() {
        Trivia result;
        int lines = 0;
        while (true) {
            const std::size_t before = at_;
            spaces();
            if (done()) {
                break;
            }
            if (peek() == '\n') {
                ++lines;
                ++at_;
            } else if (peek() == '#' && (at_ == 0 || blankAt(at_ - 1))) {
                const std::string_view comment = without_end(text_.substr(at_, lineEnd() - at_));
                if (comment.contains("prettier-ignore")) {
                    stop("A text with a prettier-ignore comment stays as it is", at_);
                }
                result.comments.push_back({.text = comment,
                                           .lines_before = lines,
                                           .to_line_end = true,
                                           .column = column()});
                lines = 0;
                at_ = lineEnd();
            } else {
                if (lines > 0 || !result.comments.empty() || at_ == 0) {
                    const std::size_t start = lineStart(at_);
                    if (text_.substr(start, at_ - start).contains('\t')) {
                        stop("A tab cannot indent YAML", std::max(before, start));
                    }
                }
                break;
            }
        }
        result.lines_after = lines;
        return result;
    }
    // After a value: nothing else can be on its line.
    void endOfLine() {
        spaces();
        if (!done() && peek() != '\n' && !(peek() == '#' && blankAt(at_ - 1))) {
            stop("Nothing can come after the value on this line", at_);
        }
    }

    // ------------------------------------------------------------ tokens

    // The end of a text in quotes that starts at `at`
    std::size_t quotedEnd(std::size_t at) const {
        const char quote = text_[at];
        for (std::size_t i = at + 1; i < text_.size(); ++i) {
            if (quote == '"' && text_[i] == '\\') {
                ++i;
            } else if (text_[i] == quote) {
                if (quote == '\'' && i + 1 < text_.size() && text_[i + 1] == '\'') {
                    ++i;
                } else {
                    return i + 1;
                }
            }
        }
        stop("The text has no end", at);
    }

    // The end of the name if "name:" starts at `at`, or 0
    std::size_t nameEnd(std::size_t at) const {
        const std::size_t end = std::min(text_.find('\n', at), text_.size());
        while (at < end && (text_[at] == '&' || text_[at] == '!')) {
            while (!blankAt(at)) {
                ++at;
            }
            while (at < end && is_blank(text_[at])) {
                ++at;
            }
        }
        if (at >= end) {
            return 0;
        }
        const auto colon = [&](std::size_t i) {
            while (i < end && is_blank(text_[i])) {
                ++i;
            }
            return i < end && text_[i] == ':' && blankAt(i + 1);
        };
        if (text_[at] == '"' || text_[at] == '\'') {
            const std::size_t after = quotedEnd(at);
            return after <= end && colon(after) ? after : 0;
        }
        if (std::string_view("[{|>%@`#,]}").contains(text_[at]) ||
            ((text_[at] == '-' || text_[at] == '?') && blankAt(at + 1))) {
            return 0;
        }
        for (std::size_t i = at; i < end; ++i) {
            if (text_[i] == ':' && blankAt(i + 1)) {
                std::size_t name = i;
                while (name > at && is_blank(text_[name - 1])) {
                    --name;
                }
                return name > at ? name : 0;
            }
            if (text_[i] == '#' && i > at && is_blank(text_[i - 1])) {
                return 0;
            }
        }
        return 0;
    }

    std::string prefix(bool flow) {
        std::string result;
        while (peek() == '&' || peek() == '!') {
            const std::size_t begin = at_;
            while (!blankAt(at_) && !(flow && std::string_view(",[]{}").contains(peek()))) {
                ++at_;
            }
            if (!result.empty()) {
                result += ' ';
            }
            result += text_.substr(begin, at_ - begin);
            spaces();
        }
        return result;
    }

    static std::vector<std::string> linesOf(std::string_view text) {
        std::vector<std::string> lines;
        while (true) {
            const std::size_t end = std::min(text.find('\n'), text.size());
            std::string_view line = text.substr(0, end);
            if (!lines.empty()) {
                line.remove_prefix(std::min(line.find_first_not_of(" \t"), line.size()));
            }
            lines.emplace_back(end < text.size() ? without_end(line) : line);
            if (end == text.size()) {
                return lines;
            }
            text.remove_prefix(end + 1);
        }
    }

    // ------------------------------------------------------------ nodes

    void deeper(int depth) const {
        if (depth >= deepest / 2) {
            stop("The lists in lists are too deep", at_);
        }
    }

    // A value starts here. Its other lines are at `least` or more to the right. Lists and names
    // cannot start on the line of the name before them, if there is one.
    YamlNode node(std::size_t least, bool after_name, int depth, Trivia before) {
        deeper(depth);
        YamlNode result;
        result.column = column();
        if (!after_name && nameEnd(at_) > 0) {
            map(result, depth, std::move(before));
            return result;
        }
        if (peek() == '?' && blankAt(at_ + 1)) {
            stop("Ord does not format YAML with ? names", at_);
        }
        if (atDash()) {
            if (after_name) {
                stop("A list must start on a line of its own", at_);
            }
            list(result, depth, std::move(before));
            return result;
        }
        result.before = std::move(before.comments);
        result.prefix = prefix(false);
        if (!result.prefix.empty() && (done() || peek() == '\n' || peek() == '#')) {
            const std::size_t back = at_;
            Trivia next = trivia();
            const bool same_level = atDash() && column() + 1 == least;
            if (finished() || (column() < least && !same_level)) {
                at_ = back;
                return result;
            }
            YamlNode content = node(least, false, depth + 1, std::move(next));
            if (!content.prefix.empty()) {
                stop("This has two anchors or tags", at_);
            }
            content.prefix = std::move(result.prefix);
            content.prefix_line = true;
            std::ranges::move(content.before, std::back_inserter(result.before));
            content.before = std::move(result.before);
            return content;
        }
        content(result, least);
        return result;
    }

    void content(YamlNode& result, std::size_t least) {
        const char c = peek();
        if (c == '|' || c == '>') {
            block(result, least);
        } else if (c == '[' || c == '{') {
            result.kind = YamlNode::Kind::Flow;
            if (starts("{{") || starts("{%")) {
                stop("Ord does not format YAML templates with {{ }}", at_);
            }
            result.flow = flow(0);
            endOfLine();
        } else if (c == '"' || c == '\'') {
            result.kind = YamlNode::Kind::Text;
            const std::size_t end = quotedEnd(at_);
            result.lines = linesOf(text_.substr(at_, end - at_));
            at_ = end;
            endOfLine();
        } else if (std::string_view("%@`,]}").contains(c)) {
            stop("A value cannot start with this", at_);
        } else {
            plain(result, least);
        }
    }

    void plain(YamlNode& result, std::size_t least) {
        result.kind = YamlNode::Kind::Text;
        const std::size_t begin = at_;
        const bool alias = peek() == '*';
        std::size_t end = begin;
        while (true) {
            const std::size_t line_end = lineEnd();
            bool comment = false;
            for (std::size_t i = at_; i < line_end; ++i) {
                if (text_[i] == ':' && blankAt(i + 1)) {
                    stop("A name with a value cannot be here", i);
                }
                if (text_[i] == '#' && i > begin && blankAt(i - 1)) {
                    comment = true;
                    at_ = i;
                    break;
                }
            }
            if (!comment) {
                at_ = line_end;
            }
            end = begin + without_end(text_.substr(begin, at_ - begin)).size();
            if (comment || alias) {
                break;
            }
            // The next line that is not empty can continue the text.
            const std::size_t next = text_.find_first_not_of(" \t\r\n", at_);
            if (next == std::string_view::npos) {
                break;
            }
            const std::size_t back = at_;
            at_ = next;
            if (column() < least || peek() == '#' || atMarker()) {
                at_ = back;
                break;
            }
        }
        at_ = end;
        result.lines = linesOf(text_.substr(begin, end - begin));
    }

    void block(YamlNode& result, std::size_t least) {
        result.kind = YamlNode::Kind::Block;
        const std::size_t begin = at_;
        result.header = peek();
        ++at_;
        std::size_t digit = 0;
        while (!blankAt(at_)) {
            const char c = peek();
            if (c >= '1' && c <= '9' && digit == 0) {
                digit = static_cast<std::size_t>(c - '0');
            } else if ((c == '-' || c == '+') && result.header.size() == 1) {
                result.header += c;
            } else {
                stop("This is not possible after | or >", at_);
            }
            ++at_;
        }
        spaces();
        if (peek() == '#') {
            block_comment_ = trivia_comment();
        }
        if (!done() && peek() != '\n') {
            stop("The text must start on the next line", at_);
        }
        const std::size_t parent = least == 0 ? 0 : least - 1;
        std::size_t indent = digit > 0 ? parent + digit : 0;
        std::size_t end = at_;
        std::vector<std::string_view> lines;
        std::size_t kept = 0; // lines up to the last one with text
        std::size_t kept_end = at_;
        while (end < text_.size()) {
            const std::size_t start = end + 1;
            const std::size_t line_end = std::min(text_.find('\n', start), text_.size());
            if (start >= text_.size()) {
                break;
            }
            const std::string_view line = text_.substr(start, line_end - start);
            const std::size_t first = std::min(line.find_first_not_of(' '), line.size());
            if (first < line.size() && line.substr(first) != "\r") {
                if (indent == 0) {
                    indent = std::max(first, least);
                }
                if (first < indent ||
                    (first == 0 && (line.starts_with("---") || line.starts_with("...")) &&
                     blankAt(start + 3))) {
                    break;
                }
                lines.push_back(line);
                kept = lines.size();
                kept_end = line_end;
            } else {
                lines.push_back(line);
            }
            end = line_end;
        }
        const bool keep = result.header.ends_with('+');
        if (!keep) {
            lines.resize(kept);
        }
        at_ = keep ? end : kept_end;
        bool first = true;
        for (std::string_view line : lines) {
            line.remove_prefix(std::min(indent, line.size()));
            if (line.find_first_not_of(' ') == std::string_view::npos) {
                line = {};
            } else if (first) {
                result.digit = line.front() == ' ';
                first = false;
            }
            result.lines.emplace_back(line);
        }
        if (least == 0 && result.digit) {
            stop("Ord does not format this text", begin);
        }
    }
    Comment trivia_comment() {
        const Comment comment{.text = without_end(text_.substr(at_, lineEnd() - at_)),
                              .to_line_end = true};
        at_ = lineEnd();
        return comment;
    }

    // What belongs to an entry after its value, and what comes before the next one. True if
    // that one is in the same column.
    bool next(YamlNode& result, Trivia& before, bool list) {
        const std::size_t back = at_;
        before = trivia();
        const std::vector<Comment> same = before.take_same_line();
        if (!same.empty()) {
            result.entries.back().after.insert(result.entries.back().after.end(), same.begin(),
                                               same.end());
        }
        const std::size_t here = column();
        if (!finished() && here == result.column && (!list || atDash()) && (list || !atDash())) {
            return true;
        }
        if (!finished() && here > result.column) {
            stop("The indentation of this line fits to nothing", at_);
        }
        // Comments that are deeper than the next line belong to this part.
        std::size_t last = same.empty() ? back : after(same.back());
        const std::size_t least = finished() && result.column == 0 ? SIZE_MAX : result.column;
        for (const Comment& comment : before.comments) {
            if (comment.column < least || (list && !finished() && here == result.column)) {
                break;
            }
            result.rest.push_back(comment);
            last = after(comment);
        }
        at_ = last;
        return false;
    }
    std::size_t after(const Comment& comment) const {
        return static_cast<std::size_t>(comment.text.data() - text_.data()) + comment.text.size();
    }

    void takeBlockComment(YamlEntry& entry) {
        if (block_comment_) {
            entry.after_key.push_back(*std::move(block_comment_));
            block_comment_.reset();
        }
    }

    void map(YamlNode& result, int depth, Trivia before) {
        result.kind = YamlNode::Kind::Map;
        do {
            YamlEntry entry{.before = std::move(before.comments),
                            .lines_before = before.lines_after};
            const std::size_t end = nameEnd(at_);
            if (end == 0) {
                stop(peek() == '?' ? "Ord does not format YAML with ? names"
                                   : "A name with a colon must be here",
                     at_);
            }
            if (starts("{{")) {
                stop("Ord does not format YAML templates with {{ }}", at_);
            }
            entry.key = prefix(false);
            if (!entry.key.empty()) {
                entry.key += ' ';
            }
            entry.key += text_.substr(at_, end - at_);
            at_ = end;
            spaces();
            ++at_; // the colon
            const std::size_t back = at_;
            Trivia inside = trivia();
            entry.after_key = inside.take_same_line();
            const std::size_t here = column();
            const bool new_line =
                inside.lines_after > 0 || !inside.comments.empty() || !entry.after_key.empty();
            const bool same_level = new_line && here == result.column && atDash();
            if (finished() || (new_line && here <= result.column && !same_level)) {
                at_ = entry.after_key.empty() ? back : after(entry.after_key.back());
            } else {
                entry.value = node(result.column + 1, !new_line, depth + 1, std::move(inside));
                entry.value.new_line = new_line;
                entry.value.flush = entry.value.column == result.column;
                takeBlockComment(entry);
            }
            result.entries.push_back(std::move(entry));
        } while (next(result, before, false));
    }

    void list(YamlNode& result, int depth, Trivia before) {
        result.kind = YamlNode::Kind::List;
        do {
            YamlEntry entry{.before = std::move(before.comments),
                            .lines_before = before.lines_after};
            ++at_; // the dash
            const std::size_t back = at_;
            Trivia inside = trivia();
            entry.after_key = inside.take_same_line();
            if (finished() || column() <= result.column) {
                at_ = entry.after_key.empty() ? back : after(entry.after_key.back());
            } else {
                entry.value = node(result.column + 1, false, depth + 1, std::move(inside));
                takeBlockComment(entry);
            }
            result.entries.push_back(std::move(entry));
        } while (next(result, before, true));
    }

    // ------------------------------------------------------------ flow

    std::string flowText(bool& plain) {
        const std::size_t begin = at_;
        plain = peek() != '"' && peek() != '\'';
        if (!plain) {
            at_ = quotedEnd(at_);
        } else {
            while (!done()) {
                const char c = peek();
                if (std::string_view(",[]{}").contains(c) ||
                    (c == ':' &&
                     (blankAt(at_ + 1) || std::string_view(",[]{}").contains(peek(1)))) ||
                    (c == '#' && blankAt(at_ - 1))) {
                    break;
                }
                ++at_;
            }
        }
        const std::string_view text = text_.substr(begin, at_ - begin);
        const std::string_view trimmed = text.substr(0, text.find_last_not_of(" \t\r\n") + 1);
        at_ = begin + trimmed.size();
        std::string result;
        for (const std::string& line : linesOf(trimmed)) { // breaks are spaces here
            if (line.empty() && !result.empty()) {
                stop("Ord does not format a text with an empty line in [ ] or { }", begin);
            }
            result += (result.empty() ? "" : " ") + line;
        }
        return result;
    }

    Value flow(int depth) {
        deeper(depth);
        Value result;
        if (starts("{{") || starts("{%")) {
            stop("Ord does not format YAML templates with {{ }}", at_);
        }
        const std::size_t prefix_begin = at_;
        if (peek() == '&' || peek() == '!') {
            prefix(true);
            result.prefix = without_end(text_.substr(prefix_begin, at_ - prefix_begin));
        }
        if (peek() != '[' && peek() != '{') {
            bool plain = false;
            result.token = flowText(plain);
            return result;
        }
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
            if (peek() == '?' && blankAt(at_ + 1)) {
                stop("Ord does not format YAML with ? names", at_);
            }
            Item item{.before = std::move(before.comments), .lines_before = before.lines_after};
            const std::size_t start = at_;
            Value first = flow(depth + 1);
            const bool quoted = start < at_ && (text_[at_ - 1] == '"' || text_[at_ - 1] == '\'' ||
                                                text_[at_ - 1] == ']' || text_[at_ - 1] == '}');
            before = trivia();
            if (peek() == ':' &&
                (quoted || blankAt(at_ + 1) || std::string_view(",[]{}").contains(peek(1)))) {
                if (first.kind != Value::Kind::Token || !before.comments.empty()) {
                    stop("Ord does not format this name", start);
                }
                ++at_;
                item.has_key = true;
                item.key =
                    (first.prefix.empty() ? "" : std::string(first.prefix) + ' ') + first.token;
                if (item.key.empty()) {
                    stop("A name must be here", start);
                }
                item.between = trivia().comments;
                if (peek() != ',' && peek() != close) {
                    item.value = flow(depth + 1);
                }
                before = trivia();
            } else {
                item.value = std::move(first);
                if (item.value.kind == Value::Kind::Token && item.value.token.empty() &&
                    item.value.prefix.empty()) {
                    stop("A value must be here", at_);
                }
            }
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
        return result;
    }

    // ------------------------------------------------------------ documents

    YamlDocument document() {
        YamlDocument result;
        Trivia before = trivia();
        if (peek() == '%' && column() == 0) {
            for (const Comment& comment : before.comments) {
                result.directives.emplace_back(comment.text);
            }
            before = {};
            while (peek() == '%' || peek() == '#') {
                result.directives.emplace_back(without_end(text_.substr(at_, lineEnd() - at_)));
                at_ = lineEnd();
                at_ = std::min(text_.find_first_not_of(" \t\r\n", at_), text_.size());
            }
            if (!starts("---")) {
                stop("A line with --- must be here", at_);
            }
        }
        if (atMarker() && starts("---")) {
            for (const Comment& comment : before.comments) {
                result.directives.emplace_back(comment.text);
            }
            at_ += 3;
            result.starts = true;
            before = trivia();
            result.after_start = before.take_same_line();
            if (!finished() && column() > 0 && before.lines_after == 0 && before.comments.empty() &&
                result.after_start.empty() && nameEnd(at_) > 0) {
                stop("A name with a value cannot be here", at_);
            }
        }
        if (finished()) {
            result.rest = std::move(before.comments);
        } else {
            result.root = node(0, false, 0, std::move(before));
            if (block_comment_) {
                stop("Ord does not format this text", at_);
            }
            Trivia end = trivia();
            result.after = end.take_same_line();
            result.rest = std::move(end.comments);
            if (!finished()) {
                stop("The indentation of this line fits to nothing", at_);
            }
        }
        if (atMarker() && starts("...")) {
            at_ += 3;
            result.ends = true;
            endOfLine();
        }
        return result;
    }

    std::optional<Comment> block_comment_; // of the last block text
};

// ---------------------------------------------------------------- meaning

void add_text(std::string& out, std::string_view text) {
    // Both kinds of quotes say the same where nothing is escaped.
    if (text.starts_with('\'')) {
        std::string inside;
        for (std::size_t i = 1; i + 1 < text.size(); ++i) {
            inside += text[i];
            if (text[i] == '\'') {
                ++i;
            }
        }
        out += inside.contains('\\') || inside.contains('"') ? "'" + inside : '"' + inside;
    } else if (text.starts_with('"')) {
        out += text.substr(0, text.size() - 1);
    } else {
        out += text;
    }
    out += '\x01';
}

void add_comments(std::string& out, const std::vector<Comment>& comments) {
    for (const Comment& comment : comments) {
        out += comment.text;
        out += '\x02';
    }
}

void add_value(std::string& out, const Value& value) {
    out += value.prefix;
    if (value.kind == Value::Kind::Token) {
        add_text(out, value.token);
        return;
    }
    out += value.kind == Value::Kind::Object ? "\x03{" : "\x03[";
    for (const Item& item : value.items) {
        add_comments(out, item.before);
        if (item.has_key) {
            add_text(out, item.key);
            out += "\x03:";
        }
        add_comments(out, item.between);
        add_value(out, item.value);
        add_comments(out, item.after);
    }
    add_comments(out, value.rest);
    out += "\x03]";
}

void add_node(std::string& out, const YamlNode& node) {
    add_comments(out, node.before);
    out += node.prefix;
    out += static_cast<char>('A' + static_cast<char>(node.kind));
    if (node.kind == YamlNode::Kind::Flow) {
        add_value(out, node.flow);
        return;
    }
    out += node.header;
    std::string lines;
    for (const std::string& line : node.lines) {
        lines += (lines.empty() ? "" : "\n") + line;
    }
    if (node.kind == YamlNode::Kind::Text) {
        add_text(out, lines);
    } else {
        out += lines;
    }
    for (const YamlEntry& entry : node.entries) {
        add_comments(out, entry.before);
        add_text(out, entry.key);
        out += "\x03:";
        add_comments(out, entry.after_key);
        add_node(out, entry.value);
        add_comments(out, entry.after);
    }
    add_comments(out, node.rest);
    out += '\x04';
}

} // namespace

std::vector<YamlDocument> read_yaml(std::string_view text) {
    return YamlReader(text).read();
}

std::string meaning_of(const std::vector<YamlDocument>& documents) {
    std::string out;
    for (const YamlDocument& document : documents) {
        for (const std::string& line : document.directives) {
            out += line + '\n';
        }
        out += document.starts ? "\x05-" : "";
        add_comments(out, document.after_start);
        add_node(out, document.root);
        add_comments(out, document.after);
        add_comments(out, document.rest);
        out += document.ends ? "\x05." : "";
    }
    return out;
}

} // namespace ord::format
