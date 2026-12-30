// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "parts.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <ranges>
#include <utility>

namespace ord::diagram {
namespace {

// Boxes with lists, and relations between them
struct Relation {
    Head begin = Head::None;
    Head end = Head::None;
    bool dashed = false;
    Label label;
    Label at_begin; // how many
    Label at_end;
};

class Boxes {
public:
    explicit Boxes(const MeasureText& measure) : painter_(measure) {}

protected:
    int box(const std::string& id) {
        const auto [found, fresh] = ids_.try_emplace(id, static_cast<int>(boxes_.size()));
        if (fresh) {
            boxes_.emplace_back();
            boxes_.back().title = label(id, true);
            places_.push_back({.parent = group_});
            note_.push_back(false);
        }
        return found->second;
    }

    Label label(std::string_view text, bool bold = false) const {
        return read_label(text, painter_.measure(), bold, 400);
    }

    void relate(int from, int to, Relation relation) {
        Edge edge{.from = from, .to = to};
        if (!relation.label.lines.empty()) {
            edge.label = {.width = relation.label.size.width + 12,
                          .height = relation.label.size.height + 4};
        } else if (!relation.at_begin.lines.empty() || !relation.at_end.lines.empty()) {
            edge.length = 2; // room for the numbers
        }
        edges_.push_back(std::move(edge));
        relations_.push_back(std::move(relation));
    }

    bool full() const { return boxes_.size() > most_nodes || edges_.size() > most_edges; }

    Result draw() {
        std::vector<bool> used(boxes_.size(), false);
        for (const Node& place : places_) {
            if (place.parent >= 0) {
                used[static_cast<std::size_t>(place.parent)] = true;
            }
        }
        for (std::size_t i = 0; i < boxes_.size(); ++i) {
            boxes_[i].measure();
            places_[i].size = boxes_[i].size;
            places_[i].group = places_[i].group && used[i];
            if (places_[i].group) {
                places_[i].header = boxes_[i].title.size.height + 4;
                places_[i].least = boxes_[i].title.size.width + 30;
            }
        }
        const DiagramSize size = lay_out(places_, edges_, direction_);
        for (std::size_t i = 0; i < boxes_.size(); ++i) {
            const Node& place = places_[i];
            if (place.group) {
                painter_.rectangle(place.center, place.size, 12, DiagramColor::Group,
                                   DiagramColor::Border);
                painter_.label(boxes_[i].title,
                               {.x = place.center.x - (place.size.width / 2) + 14,
                                .y = place.center.y - (place.size.height / 2) + 8 +
                                     (boxes_[i].title.size.height / 2)},
                               DiagramColor::Muted, Diagram::Align::Left);
            }
        }
        for (std::size_t i = 0; i < edges_.size(); ++i) {
            const Relation& relation = relations_[i];
            painter_.edge(edges_[i].points, relation.begin, relation.end, 1.4, relation.dashed);
        }
        for (std::size_t i = 0; i < edges_.size(); ++i) {
            const Relation& relation = relations_[i];
            painter_.edge_label(relation.label, edges_[i].label_center);
            number(relation.at_end, edges_[i].points);
            std::ranges::reverse(edges_[i].points);
            number(relation.at_begin, edges_[i].points);
        }
        for (std::size_t i = 0; i < boxes_.size(); ++i) {
            const Node& place = places_[i];
            if (note_[i]) {
                painter_.rectangle(place.center, place.size, 4, DiagramColor::Note,
                                   DiagramColor::Border);
                painter_.label(boxes_[i].title, place.center);
            } else if (!place.group) {
                boxes_[i].draw(painter_, place.center);
            }
        }
        return painter_.finish(size);
    }

    Painter painter_;
    Direction direction_ = Direction::Down;
    int group_ = -1;
    std::map<std::string, int> ids_;
    std::vector<Box> boxes_;
    std::vector<Node> places_;
    std::vector<bool> note_;
    std::vector<Edge> edges_;
    std::vector<Relation> relations_;

private:
    // Beside the line, at its end
    void number(const Label& label, const std::vector<DiagramPoint>& line) {
        if (label.lines.empty()) {
            return;
        }
        const DiagramPoint end = line.back();
        const DiagramPoint at = point_before_end(line, 24);
        const bool upright = std::abs(end.y - at.y) > std::abs(end.x - at.x);
        painter_.label(label,
                       upright ? DiagramPoint{.x = at.x + 8 + (label.size.width / 2), .y = at.y}
                               : DiagramPoint{.x = at.x, .y = at.y - 4 - (label.size.height / 2)},
                       DiagramColor::Muted);
    }
};

class Classes : public Boxes {
public:
    using Boxes::Boxes;

    Result read(const std::vector<Line>& lines) {
        for (const Line& line : lines | std::views::drop(1)) {
            if (!statement(line.text) || full()) {
                return fail(line);
            }
        }
        return class_ || group_ >= 0 ? fail(lines.back()) : draw();
    }

private:
    // List~T~ is List<T>.
    static std::string with_types(std::string_view text) {
        std::string result;
        bool open = false;
        for (const char c : text) {
            if (c == '~') {
                open = !open;
                result += open ? "&lt;" : "&gt;";
            } else {
                result += c;
            }
        }
        return result;
    }

    static std::string_view name_of(std::string_view text) {
        text = trim(text.substr(0, text.find(":::")));
        if (text.size() > 1 && text.front() == '`' && text.back() == '`') {
            text = text.substr(1, text.size() - 2);
        }
        return text;
    }

    // Name, Name~T~ or Name["text"]
    std::optional<int> class_of(std::string_view text) {
        text = name_of(text);
        std::string_view title;
        if (const std::size_t bracket = text.find('[');
            bracket != std::string_view::npos && text.ends_with(']')) {
            title = text.substr(bracket + 1, text.size() - bracket - 2);
            text = trim(text.substr(0, bracket));
        }
        const std::string_view id = text.substr(0, text.find('~'));
        if (id.empty() || id.contains(' ') || id.contains('{')) {
            return {};
        }
        const int made = box(std::string(id));
        Box& now = boxes_[static_cast<std::size_t>(made)];
        if (!title.empty()) {
            now.title = label(title, true);
        } else if (id.size() < text.size()) {
            now.title = label(with_types(text), true);
        }
        if (now.lists.empty() && !places_[static_cast<std::size_t>(made)].group) {
            now.lists.resize(2);
        }
        return made;
    }

    void add_member(int to, std::string_view text) {
        Box& now = boxes_[static_cast<std::size_t>(to)];
        now.lists.resize(2);
        if (text.starts_with("<<") && text.ends_with(">>")) {
            now.over = label("«" + std::string(text.substr(2, text.size() - 4)) + "»");
            return;
        }
        const bool method = text.contains(')');
        if (text.ends_with('$') || text.ends_with('*')) {
            text.remove_suffix(1); // static and abstract
        }
        now.lists[method ? 1 : 0].push_back(label(with_types(text)));
    }

    bool statement(std::string_view text) {
        if (class_) {
            if (text == "}") {
                class_.reset();
            } else {
                add_member(*class_, text);
            }
            return true;
        }
        if (text == "}") {
            const bool open = group_ >= 0;
            group_ = -1;
            return open;
        }
        if (is_extra(text)) {
            return true;
        }
        std::string_view rest = text;
        const std::string_view word = take_word(rest);
        if (word == "direction") {
            const auto direction = direction_of(rest);
            direction_ = direction.value_or(direction_);
            return direction.has_value();
        }
        if (word == "class") {
            const bool all = rest.ends_with("}") && rest.contains('{');
            const std::size_t brace = rest.find('{');
            const auto made = class_of(rest.substr(0, brace));
            if (!made) {
                return false;
            }
            places_[static_cast<std::size_t>(*made)].parent = group_;
            if (brace != std::string_view::npos && !all) {
                class_ = *made;
                if (const std::string_view first = trim(rest.substr(brace + 1)); !first.empty()) {
                    add_member(*made, first);
                }
            } else if (all) {
                const std::string_view inside =
                    trim(rest.substr(brace + 1, rest.size() - brace - 2));
                if (!inside.empty()) {
                    add_member(*made, inside);
                }
            }
            return true;
        }
        if (word == "namespace" && rest.ends_with('{')) {
            const std::string name(trim(rest.substr(0, rest.size() - 1)));
            const int made = box(" " + name);
            boxes_[static_cast<std::size_t>(made)].title = label(name, true);
            places_[static_cast<std::size_t>(made)].group = true;
            places_[static_cast<std::size_t>(made)].parent = -1;
            group_ = made;
            return true;
        }
        if (word == "note") {
            return add_note(rest);
        }
        if (text.starts_with("<<")) {
            const std::size_t end = text.find(">>");
            const auto made = end == std::string_view::npos ? std::optional<int>()
                                                            : class_of(text.substr(end + 2));
            if (made) {
                add_member(*made, text.substr(0, end + 2));
            }
            return made.has_value();
        }
        if (const auto done = relation(text)) {
            return *done;
        }
        const std::size_t colon = text.find(':');
        const auto made = class_of(text.substr(0, colon));
        if (made && colon != std::string_view::npos && !text.substr(colon).starts_with(":::")) {
            add_member(*made, trim(text.substr(colon + 1)));
        }
        return made.has_value();
    }

    bool add_note(std::string_view text) {
        std::optional<int> about;
        if (take(text, "for ")) {
            text = trim(text);
            about = class_of(take_word(text));
        }
        const int made = box(" note " + std::to_string(boxes_.size()));
        boxes_[static_cast<std::size_t>(made)].title = label(text);
        note_[static_cast<std::size_t>(made)] = true;
        if (about) {
            places_[static_cast<std::size_t>(made)].parent =
                places_[static_cast<std::size_t>(*about)].parent;
            relate(*about, made, {.dashed = true});
        }
        return true;
    }

    // Nothing if the line has no relation
    std::optional<bool> relation(std::string_view text) {
        std::size_t line = std::string_view::npos;
        bool quoted = false;
        for (std::size_t i = 0; i + 1 < text.size() && line == std::string_view::npos; ++i) {
            quoted = text[i] == '"' ? !quoted : quoted;
            if (text[i] == ':' && !quoted) {
                return {};
            }
            if (!quoted && (text.substr(i).starts_with("--") || text.substr(i).starts_with(".."))) {
                line = i;
            }
        }
        if (line == std::string_view::npos) {
            return {};
        }
        Relation made{.dashed = text[line] == '.'};
        std::string_view left = text.substr(0, line);
        std::string_view right = text.substr(line + 2);
        struct End {
            std::string_view left;
            std::string_view right;
            Head head;
        };
        static constexpr std::array<End, 5> ends{{{"<|", "|>", Head::Triangle},
                                                  {"()", "()", Head::Circle},
                                                  {"<", ">", Head::Arrow},
                                                  {"*", "*", Head::Diamond},
                                                  {"o", "o", Head::HollowDiamond}}};
        for (const End& end : ends) {
            // An o belongs to the line only if it is not the end of a name.
            const bool free = end.left != "o" || left.size() < 2 || !is_word(left[left.size() - 2]);
            if (made.begin == Head::None && left.ends_with(end.left) && free) {
                made.begin = end.head;
                left.remove_suffix(end.left.size());
            }
            const bool open = end.right != "o" || right.size() < 2 || !is_word(right[1]);
            if (made.end == Head::None && right.starts_with(end.right) && open) {
                made.end = end.head;
                right.remove_prefix(end.right.size());
            }
        }
        left = trim(left);
        right = trim(right);
        if (left.ends_with('"')) {
            const std::size_t quote = left.rfind('"', left.size() - 2);
            if (left.size() < 2 || quote == std::string_view::npos) {
                return false;
            }
            made.at_begin = label(left.substr(quote));
            left = left.substr(0, quote);
        }
        if (right.starts_with('"')) {
            const std::size_t quote = right.find('"', 1);
            if (quote == std::string_view::npos) {
                return false;
            }
            made.at_end = label(right.substr(0, quote + 1));
            right = right.substr(quote + 1);
        }
        std::size_t colon = right.find(':');
        if (colon != std::string_view::npos && right.substr(colon).starts_with(":::")) {
            colon = right.find(':', colon + 3);
        }
        if (colon != std::string_view::npos) {
            made.label = label(right.substr(colon + 1));
            right = right.substr(0, colon);
        }
        const auto from = class_of(left);
        const auto to = class_of(right);
        if (!from || !to) {
            return false;
        }
        relate(*from, *to, std::move(made));
        return true;
    }

    std::optional<int> class_; // whose members come now
};

class Entities : public Boxes {
public:
    using Boxes::Boxes;

    Result read(const std::vector<Line>& lines) {
        for (const Line& line : lines | std::views::drop(1)) {
            if (!statement(line.text) || full()) {
                return fail(line);
            }
        }
        return entity_ ? fail(lines.back()) : draw();
    }

private:
    // NAME, "A name" or NAME["text"]
    std::optional<int> entity_of(std::string_view text) {
        text = trim(text.substr(0, text.find(":::")));
        std::string_view title;
        if (const std::size_t bracket = text.find('[');
            bracket != std::string_view::npos && text.ends_with(']')) {
            title = text.substr(bracket + 1, text.size() - bracket - 2);
            text = trim(text.substr(0, bracket));
        }
        const std::string id = plain_label(text);
        if (id.empty() || (text.front() != '"' && id.contains(' '))) {
            return {};
        }
        const int made = box(id);
        if (!title.empty()) {
            boxes_[static_cast<std::size_t>(made)].title = label(title, true);
        }
        return made;
    }

    bool statement(std::string_view text) {
        if (entity_) {
            if (text == "}") {
                entity_.reset();
                return true;
            }
            Box& now = boxes_[static_cast<std::size_t>(*entity_)];
            now.lists.resize(1);
            now.lists[0].push_back(label(text));
            return true;
        }
        if (is_extra(text) || text.starts_with("title ") || text.starts_with("class ")) {
            return true;
        }
        std::string_view rest = text;
        if (take_word(rest) == "direction") {
            const auto direction = direction_of(rest);
            direction_ = direction.value_or(direction_);
            return direction.has_value();
        }
        if (const auto done = relation(text)) {
            return *done;
        }
        const std::size_t brace = text.find('{');
        const auto made = entity_of(text.substr(0, brace));
        if (made && brace != std::string_view::npos && !text.ends_with('}')) {
            entity_ = *made;
        }
        return made.has_value();
    }

    std::optional<bool> relation(std::string_view text) {
        struct End {
            std::string_view left;
            std::string_view right;
            Head head;
        };
        static constexpr std::array<End, 4> ends{{{"|o", "o|", Head::MaybeOne},
                                                  {"||", "||", Head::One},
                                                  {"}o", "o{", Head::MaybeMany},
                                                  {"}|", "|{", Head::Many}}};
        for (std::size_t i = 2; i + 4 <= text.size(); ++i) {
            const std::string_view middle = text.substr(i, 2);
            if (middle != "--" && middle != ".." && middle != ".-" && middle != "-.") {
                continue;
            }
            const auto* const left = std::ranges::find(ends, text.substr(i - 2, 2), &End::left);
            const auto* const right = std::ranges::find(ends, text.substr(i + 2, 2), &End::right);
            if (left == ends.end() || right == ends.end()) {
                continue;
            }
            std::string_view to = text.substr(i + 4);
            Relation made{.begin = left->head, .end = right->head, .dashed = middle != "--"};
            if (const std::size_t colon = to.find(':');
                colon != std::string_view::npos && !to.substr(colon).starts_with(":::")) {
                made.label = label(to.substr(colon + 1));
                to = to.substr(0, colon);
            }
            const auto a = entity_of(text.substr(0, i - 2));
            const auto b = entity_of(to);
            if (!a || !b) {
                return false;
            }
            relate(*a, *b, std::move(made));
            edges_.back().length = 2;
            return true;
        }
        return {};
    }

    std::optional<int> entity_;
};

} // namespace

Result read_classes(const std::vector<Line>& lines, const MeasureText& measure) {
    return Classes(measure).read(lines);
}

Result read_entities(const std::vector<Line>& lines, const MeasureText& measure) {
    return Entities(measure).read(lines);
}

} // namespace ord::diagram
