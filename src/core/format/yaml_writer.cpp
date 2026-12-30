// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/format/yaml.h"

#include "core/format/problem.h"

#include <algorithm>
#include <utility>

namespace ord::format {
namespace {

class YamlWriter {
public:
    explicit YamlWriter(const FormatRules& rules)
        : rules_(withSpaces(rules)), page_(rules_), tree_(page_, rules_, style(rules_)) {}

    std::string run(std::vector<YamlDocument>& documents) {
        for (std::size_t i = 0; i < documents.size(); ++i) {
            YamlDocument& one = documents[i];
            // Without this line it would be a part of the document before.
            if (i > 0 && !one.starts && !documents[i - 1].ends) {
                stop("Ord does not format this text");
            }
            for (const std::string& directive : one.directives) {
                line({});
                page_.add(directive);
            }
            if (one.starts) {
                line({});
                page_.add("---");
                tree_.comments(one.after_start);
            }
            if (one.root.kind != YamlNode::Kind::Empty || !one.root.prefix.empty()) {
                root(one.root);
                tree_.comments(one.after);
            }
            for (const Comment& comment : one.rest) {
                line({}, comment.lines_before > 1);
                page_.add(comment.text);
            }
            if (one.ends) {
                line({});
                page_.add("...");
            }
        }
        return page_.take();
    }

private:
    static FormatRules withSpaces(FormatRules rules) {
        rules.indentation.tabs = false; // YAML permits no tabs
        rules.indentation.width = std::max(rules.indentation.width, 2);
        rules.width -= static_cast<int>(rules.base.size());
        rules.base.clear(); // comes later
        return rules;
    }
    static Style style(const FormatRules& rules) {
        Style style;
        style.comma = rules.trailing_comma ? Style::Comma::Always : Style::Comma::Never;
        return style;
    }

    void line(const std::string& indent, bool blank = false) {
        if (!page_.empty()) {
            page_.line(indent, blank);
        }
    }

    void root(YamlNode& node) {
        for (const Comment& comment : node.before) {
            line({}, comment.lines_before > 1);
            page_.add(comment.text);
        }
        if (node.kind == YamlNode::Kind::Map || node.kind == YamlNode::Kind::List) {
            if (!node.prefix.empty()) {
                line({});
                page_.add(node.prefix);
            }
            entries(node, {}, false);
            return;
        }
        line({});
        value(node, {}, {}, false);
    }

    std::string text(std::string_view token) const {
        if (!rules_.prettier || token.size() < 2) {
            return std::string(token);
        }
        const char quote = token.front();
        if ((quote != '"' && quote != '\'') || quote == (rules_.single_quote ? '\'' : '"') ||
            token.back() != quote) {
            return std::string(token);
        }
        const std::string_view inside = token.substr(1, token.size() - 2);
        if (inside.contains('\\') || inside.contains('"') ||
            (quote == '"' && inside.contains('\''))) {
            return std::string(token);
        }
        const char other = quote == '"' ? '\'' : '"';
        std::string result(1, other);
        for (std::size_t i = 0; i < inside.size(); ++i) {
            result += inside[i];
            if (inside[i] == '\'') {
                ++i; // it was written twice
            }
        }
        return result + other;
    }
    void quotes(Value& value) const {
        value.token = text(value.token);
        for (Item& item : value.items) {
            item.key = text(item.key);
            quotes(item.value);
        }
    }

    // All but maps and lists. The other lines go to `indent`.
    void value(YamlNode& node, const std::string& parent, const std::string& indent,
               bool with_space) {
        const auto space = [&] {
            if (with_space) {
                page_.add(" ");
            }
            with_space = true;
        };
        if (!node.prefix.empty()) {
            space();
            page_.add(node.prefix);
        }
        switch (node.kind) {
        case YamlNode::Kind::Text: {
            space();
            std::string all;
            for (const std::string& one : node.lines) {
                all += (all.empty() ? "" : "\n") + one;
            }
            all = text(all);
            std::string_view rest = all;
            for (bool first = true; !rest.empty() || first; first = false) {
                const std::size_t end = std::min(rest.find('\n'), rest.size());
                if (end == 0) {
                    page_.add("\n");
                } else {
                    if (!first) {
                        page_.line(indent);
                    }
                    page_.add(rest.substr(0, end));
                }
                rest.remove_prefix(std::min(end + 1, rest.size()));
            }
            break;
        }
        case YamlNode::Kind::Block:
            space();
            page_.add(node.header.substr(0, 1));
            if (node.digit) {
                page_.add(std::to_string(indent.size() - parent.size()));
            }
            page_.add(node.header.substr(1));
            break;
        case YamlNode::Kind::Flow:
            space();
            quotes(node.flow);
            tree_.write(node.flow, indent.substr(0, parent.size()));
            break;
        default:
            break;
        }
    }
    void blockLines(const YamlNode& node, const std::string& indent) {
        for (const std::string& one : node.lines) {
            if (one.empty()) {
                page_.add("\n");
            } else {
                page_.line(indent);
                page_.add(one);
            }
        }
    }

    // `inside`: the first entry continues the line of a dash.
    void entries(YamlNode& node, const std::string& indent, bool inside) {
        const bool list = node.kind == YamlNode::Kind::List;
        bool first = true;
        for (YamlEntry& entry : node.entries) {
            for (const Comment& comment : entry.before) {
                if (!std::exchange(inside, false)) {
                    line(indent, !first && comment.lines_before > 1);
                }
                first = false;
                page_.add(comment.text);
            }
            if (!std::exchange(inside, false)) {
                line(indent, !first && entry.lines_before > 1);
            }
            first = false;
            if (list) {
                page_.add("-");
                item(entry, indent);
            } else {
                name(entry, indent);
            }
        }
        for (const Comment& comment : node.rest) {
            line(indent, comment.lines_before > 1);
            page_.add(comment.text);
        }
    }

    static bool collection(const YamlNode& node) {
        return node.kind == YamlNode::Kind::Map || node.kind == YamlNode::Kind::List;
    }

    void item(YamlEntry& entry, const std::string& indent) {
        const std::string inner = indent + "  ";
        YamlNode& node = entry.value;
        if (collection(node)) {
            if (!node.prefix.empty()) {
                page_.add(" ");
                page_.add(node.prefix);
            }
            tree_.comments(entry.after_key);
            const bool same_line = node.prefix.empty() && entry.after_key.empty();
            if (same_line) {
                page_.add(" ");
            }
            entries(node, inner, same_line);
            tree_.comments(entry.after);
            return;
        }
        scalar(entry, indent, inner);
    }

    void name(YamlEntry& entry, const std::string& indent) {
        const bool plain = entry.key.front() == '"' || entry.key.front() == '\'';
        page_.add(plain ? text(entry.key) : entry.key);
        page_.add(":");
        YamlNode& node = entry.value;
        if (collection(node)) {
            if (!node.prefix.empty()) {
                page_.add(" ");
                page_.add(node.prefix);
            }
            tree_.comments(entry.after_key);
            const bool flush = node.kind == YamlNode::Kind::List && node.flush;
            entries(node, flush ? indent : indent + page_.step(), false);
            tree_.comments(entry.after);
            return;
        }
        scalar(entry, indent, indent + page_.step());
    }

    void scalar(YamlEntry& entry, const std::string& indent, const std::string& inner) {
        YamlNode& node = entry.value;
        const bool on_own_line =
            !node.before.empty() ||
            (node.kind != YamlNode::Kind::Block && !entry.after_key.empty() &&
             (node.kind != YamlNode::Kind::Empty || !node.prefix.empty())) ||
            (node.new_line && node.kind == YamlNode::Kind::Text &&
             (node.lines.size() > 1 ||
              page_.column() + 1 + characters(node.lines.front()) > page_.width()));
        if (on_own_line) {
            tree_.comments(entry.after_key);
            for (const Comment& comment : node.before) {
                page_.line(inner, comment.lines_before > 1);
                page_.add(comment.text);
            }
            page_.line(inner);
            value(node, indent, inner, false);
        } else {
            value(node, indent, inner, true);
            tree_.comments(entry.after_key);
        }
        if (node.kind == YamlNode::Kind::Block) {
            blockLines(node, inner);
        }
        tree_.comments(entry.after);
    }

    FormatRules rules_;
    Page page_;
    TreeWriter tree_;
};

} // namespace

std::string format_yaml(std::string_view text, const FormatRules& rules) {
    std::vector<YamlDocument> documents = read_yaml(text);
    const std::string meaning = meaning_of(documents);
    std::string result = YamlWriter(rules).run(documents);
    std::string again;
    try {
        again = meaning_of(read_yaml(result));
    } catch (const Stop&) {
        again = "\n";
    }
    if (again != meaning) {
        stop("Ord does not format this text");
    }
    if (rules.base.empty()) {
        return result;
    }
    std::string based;
    for (const char c : result) {
        if (c != '\n' && based.ends_with('\n')) {
            based += rules.base;
        }
        based += c;
    }
    return based;
}

} // namespace ord::format
