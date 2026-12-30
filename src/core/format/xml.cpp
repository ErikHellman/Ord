// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/format/tree.h"

#include <algorithm>
#include <utility>

namespace ord::format {
namespace {

constexpr std::string_view space = " \t\r\n";

class XmlFormatter : Reader {
public:
    XmlFormatter(std::string_view text, const FormatRules& rules)
        : Reader(text), page_(rules), part_(rules.part) {}

    std::string run() {
        std::vector<Node> nodes;
        readNodes(nodes, {}, 0);
        const auto roots = std::ranges::count(nodes, Node::Kind::Element, &Node::kind);
        for (const Node& node : nodes) {
            if (node.kind == Node::Kind::Text) {
                stop("Text can only be in an element", node.begin);
            }
        }
        if (!part_ && roots != 1) {
            stop(roots == 0 ? "This text has no element"
                            : "Only one element can contain all others",
                 roots == 0 ? std::nullopt : std::optional(secondRoot(nodes)));
        }
        bool first = true;
        for (const Node& node : nodes) {
            if (!first) {
                page_.line({}, node.lines_before > 1);
            }
            first = false;
            write(node, {});
        }
        return page_.take();
    }

private:
    struct Node {
        enum class Kind : std::uint8_t { Element, Text, Other };
        Kind kind = Kind::Other;
        std::size_t begin = 0;
        std::size_t end = 0;
        int lines_before = 0;
        std::string_view name;
        std::vector<std::string> attributes;
        bool closed = false; // <a/>
        bool stays = false;  // spaces can count in it
        std::vector<Node> children;
    };

    static std::size_t secondRoot(const std::vector<Node>& nodes) {
        const auto first = std::ranges::find(nodes, Node::Kind::Element, &Node::kind);
        return std::ranges::find(first + 1, nodes.end(), Node::Kind::Element, &Node::kind)->begin;
    }

    void skipTo(std::string_view what, const char* problem) {
        const std::size_t found = text_.find(what, at_);
        if (found == std::string_view::npos) {
            stop(problem, at_);
        }
        at_ = found + what.size();
    }

    std::string_view name() {
        const std::size_t begin = at_;
        at_ = std::min(text_.find_first_of(" \t\r\n/>=<\"'", at_), text_.size());
        if (at_ == begin) {
            stop("A name must be here", begin);
        }
        return text_.substr(begin, at_ - begin);
    }
    void skipSpace() { at_ = std::min(text_.find_first_not_of(space, at_), text_.size()); }

    // Reads up to the closing tag of `parent`, or to the end.
    void readNodes(std::vector<Node>& nodes, std::string_view parent, int depth) {
        const std::size_t begin = at_;
        int lines = 0;
        while (!done()) {
            Node node{.begin = at_};
            if (peek() != '<') {
                const std::size_t end = std::min(text_.find('<', at_), text_.size());
                const std::string_view text = text_.substr(at_, end - at_);
                at_ = end;
                if (text.find_first_not_of(space) == std::string_view::npos) {
                    lines = static_cast<int>(std::ranges::count(text, '\n'));
                    continue;
                }
                node.kind = Node::Kind::Text;
            } else if (starts("<!--")) {
                at_ += 4;
                skipTo("-->", "The comment has no end");
            } else if (starts("<![CDATA[")) {
                skipTo("]]>", "The text has no end");
                node.kind = Node::Kind::Text;
            } else if (starts("<?")) {
                skipTo("?>", "This has no ?>");
            } else if (starts("<!")) {
                declaration();
            } else if (starts("</")) {
                if (parent.empty()) {
                    stop("This closes no element", at_);
                }
                return;
            } else {
                if (depth >= deepest) {
                    stop("The elements in elements are too deep", at_);
                }
                element(node, depth);
            }
            node.end = at_;
            node.lines_before = std::exchange(lines, 0);
            nodes.push_back(std::move(node));
        }
        if (!parent.empty()) {
            stop("This element has no end", begin == 0 ? 0 : text_.rfind('<', begin - 1));
        }
    }

    void declaration() {
        const std::size_t begin = at_;
        int depth = 0;
        for (; !done(); ++at_) {
            const char c = peek();
            if (c == '"' || c == '\'') {
                const std::size_t end = text_.find(c, at_ + 1);
                if (end == std::string_view::npos) {
                    break;
                }
                at_ = end;
            } else if (starts("<!--")) {
                skipTo("-->", "The comment has no end");
                --at_;
            } else if (c == '[') {
                ++depth;
            } else if (c == ']') {
                --depth;
            } else if (c == '>' && depth <= 0) {
                ++at_;
                return;
            }
        }
        stop("The declaration has no end", begin);
    }

    void element(Node& node, int depth) {
        node.kind = Node::Kind::Element;
        ++at_;
        node.name = name();
        while (true) {
            const std::size_t before = at_;
            skipSpace();
            if (done() || peek() == '<') {
                stop("The tag has no >", node.begin);
            }
            if (starts("/>")) {
                at_ += 2;
                node.closed = true;
                return;
            }
            if (peek() == '>') {
                ++at_;
                break;
            }
            if (before == at_) {
                stop("A space must be here", at_);
            }
            attribute(node);
        }
        const std::size_t inside = at_;
        readNodes(node.children, node.name, depth + 1);
        const std::size_t end = at_;
        at_ += 2;
        const std::string_view closing = name();
        if (closing != node.name) {
            stop("This does not close the element before it", end);
        }
        skipSpace();
        if (peek() != '>') {
            stop("The tag has no >", end);
        }
        ++at_;
        node.stays = node.stays || node.children.empty() ||
                     std::ranges::contains(node.children, Node::Kind::Text, &Node::kind);
        if (end == inside) { // <a></a>
            node.stays = true;
        }
    }

    void attribute(Node& node) {
        const std::string_view key = name();
        skipSpace();
        if (peek() != '=') {
            stop("An equals sign must be here", at_);
        }
        ++at_;
        skipSpace();
        const char quote = peek();
        if (quote != '"' && quote != '\'') {
            stop("The value must be in quotes", at_);
        }
        const std::size_t begin = at_;
        const std::size_t end = text_.find(quote, at_ + 1);
        if (end == std::string_view::npos) {
            stop("The value has no end", begin);
        }
        at_ = end + 1;
        const std::string_view value = text_.substr(begin, at_ - begin);
        node.stays =
            node.stays || (key == "xml:space" && value.substr(1, value.size() - 2) == "preserve");
        node.attributes.push_back(std::string(key) + '=' + std::string(value));
    }

    void write(const Node& node, const std::string& indent) {
        if (node.kind != Node::Kind::Element || (node.stays && !emptyTag(node))) {
            page_.add(text_.substr(node.begin, node.end - node.begin));
            return;
        }
        page_.add("<");
        page_.add(node.name);
        const std::string_view end = node.closed ? "/>" : ">";
        std::size_t width = page_.column() + end.size() + (node.stays ? node.name.size() + 3 : 0);
        bool lines = false;
        for (const std::string& attribute : node.attributes) {
            width += 1 + characters(attribute);
            lines = lines || attribute.contains('\n');
        }
        const bool one_line = node.attributes.size() < 2 || (width <= page_.width() && !lines);
        for (const std::string& attribute : node.attributes) {
            if (one_line) {
                page_.add(" ");
            } else {
                page_.line(indent + page_.step());
            }
            page_.add(attribute);
        }
        page_.add(end);
        if (node.closed) {
            return;
        }
        bool first = true;
        for (const Node& child : node.children) {
            page_.line(indent + page_.step(), !first && child.lines_before > 1);
            first = false;
            write(child, indent + page_.step());
        }
        if (!first) {
            page_.line(indent);
        }
        page_.add("</");
        page_.add(node.name);
        page_.add(">");
    }

    // <a x="1"></a>, where only the tag has a layout
    bool emptyTag(const Node& node) const {
        return node.children.empty() && text_[node.begin] == '<' &&
               text_.substr(0, text_.rfind('<', node.end - 1)).ends_with('>');
    }

    Page page_;
    bool part_;
};

} // namespace

std::string format_xml(std::string_view text, const FormatRules& rules) {
    return XmlFormatter(text, rules).run();
}

} // namespace ord::format
