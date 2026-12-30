// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "parts.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>
#include <ranges>
#include <utility>

namespace ord::diagram {
namespace {

enum class Form : std::uint8_t {
    Box,
    Round,
    Pill,
    Double, // with a second line at its sides
    Cylinder,
    Circle,
    DoubleCircle,
    Flag,
    Diamond,
    Hexagon,
    LeanRight,
    LeanLeft,
    Trapezoid,
    TrapezoidUp,
};

struct FlowNode {
    std::string id;
    std::string text;
    Form form = Form::Box;
    bool named = false; // has a text of its own
};

struct FlowEdge {
    Head begin = Head::None;
    Head end = Head::None;
    double width = 1.4;
    bool dashed = false;
    bool hidden = false;
    int length = 1;
    std::string text;
};

struct Bracket {
    std::string_view begin;
    std::string_view end;
    Form form;
};
// Longer ones first
constexpr std::array<Bracket, 16> brackets{{{"(((", ")))", Form::DoubleCircle},
                                            {"([", "])", Form::Pill},
                                            {"((", "))", Form::Circle},
                                            {"(", ")", Form::Round},
                                            {"[[", "]]", Form::Double},
                                            {"[(", ")]", Form::Cylinder},
                                            {"[/", "/]", Form::LeanRight},
                                            {"[/", "\\]", Form::Trapezoid},
                                            {"[\\", "\\]", Form::LeanLeft},
                                            {"[\\", "/]", Form::TrapezoidUp},
                                            {"[", "]", Form::Box},
                                            {"{{", "}}", Form::Hexagon},
                                            {"{", "}", Form::Diamond},
                                            {">", "]", Form::Flag},
                                            {"(-", "-)", Form::Pill},
                                            {"[|", "|]", Form::Box}}};

// The names that a node can have in @{ shape: … }
constexpr std::array<std::pair<std::string_view, Form>, 27> forms{
    {{"rect", Form::Box},           {"rounded", Form::Round},      {"stadium", Form::Pill},
     {"pill", Form::Pill},          {"fr-rect", Form::Double},     {"subproc", Form::Double},
     {"cyl", Form::Cylinder},       {"db", Form::Cylinder},        {"database", Form::Cylinder},
     {"circle", Form::Circle},      {"circ", Form::Circle},        {"dbl-circ", Form::DoubleCircle},
     {"odd", Form::Flag},           {"diam", Form::Diamond},       {"diamond", Form::Diamond},
     {"decision", Form::Diamond},   {"question", Form::Diamond},   {"hex", Form::Hexagon},
     {"hexagon", Form::Hexagon},    {"prepare", Form::Hexagon},    {"lean-r", Form::LeanRight},
     {"in-out", Form::LeanRight},   {"lean-l", Form::LeanLeft},    {"trap-b", Form::Trapezoid},
     {"priority", Form::Trapezoid}, {"trap-t", Form::TrapezoidUp}, {"manual", Form::TrapezoidUp}}};

// Finds a text that is not in quotes.
std::size_t find_plain(std::string_view text, std::string_view wanted) {
    bool quoted = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '"') {
            quoted = !quoted;
        } else if (!quoted && text.substr(i).starts_with(wanted)) {
            return i;
        }
    }
    return std::string_view::npos;
}

std::size_t count_front(std::string_view text, char c) {
    return std::min(text.find_first_not_of(c), text.size());
}

Head take_head(std::string_view& text) {
    if (take(text, ">")) {
        return Head::Arrow;
    }
    if (take(text, "x")) {
        return Head::Cross;
    }
    return take(text, "o") ? Head::Circle : Head::None;
}

std::optional<FlowEdge> take_edge(std::string_view& text) {
    std::string_view rest = text;
    FlowEdge edge;
    if (!rest.empty() && (rest[0] == '<' || rest[0] == 'x' || rest[0] == 'o') && rest.size() > 2 &&
        (rest[1] == '-' || rest[1] == '=')) {
        edge.begin = rest[0] == '<' ? Head::Arrow : rest[0] == 'x' ? Head::Cross : Head::Circle;
        rest.remove_prefix(1);
    }
    const auto length = [&edge](std::size_t count, std::size_t usual) {
        edge.length =
            static_cast<int>(std::clamp<std::size_t>(count, usual, usual + 9) - usual) + 1;
    };
    if (rest.starts_with("~~~")) {
        const std::size_t count = count_front(rest, '~');
        rest.remove_prefix(count);
        edge.hidden = true;
        length(count, 3);
    } else if (take(rest, "-.")) {
        edge.dashed = true;
        std::size_t dots = 1 + count_front(rest, '.');
        rest.remove_prefix(dots - 1);
        if (!rest.starts_with('-')) {
            const std::size_t end = find_plain(rest, ".-");
            if (end == std::string_view::npos) {
                return {};
            }
            edge.text = trim(rest.substr(0, end));
            rest.remove_prefix(end);
            dots = count_front(rest, '.');
            rest.remove_prefix(dots);
        }
        rest.remove_prefix(1);
        length(dots, 1);
        edge.end = take_head(rest);
    } else if (rest.starts_with("--") || rest.starts_with("==")) {
        const char mark = rest[0];
        edge.width = mark == '=' ? 3 : 1.4;
        std::size_t count = count_front(rest, mark);
        rest.remove_prefix(count);
        edge.end = take_head(rest);
        if (count == 2 && edge.end == Head::None) {
            const std::array<char, 2> twice{mark, mark};
            const std::size_t end = find_plain(rest, {twice.data(), 2});
            if (end == std::string_view::npos) {
                return {};
            }
            edge.text = trim(rest.substr(0, end));
            rest.remove_prefix(end);
            count = count_front(rest, mark);
            rest.remove_prefix(count);
            edge.end = take_head(rest);
        }
        length(count, edge.end == Head::None ? 3 : 2);
    } else {
        return {};
    }
    rest = trim(rest);
    if (take(rest, "|")) {
        const std::size_t end = find_plain(rest, "|");
        if (end == std::string_view::npos) {
            return {};
        }
        edge.text = trim(rest.substr(0, end));
        rest = trim(rest.substr(end + 1));
    }
    text = rest;
    return edge;
}

DiagramSize size_of(Form form, const Label& label) {
    const double w = label.size.width;
    const double h = label.size.height;
    switch (form) {
    case Form::Circle:
    case Form::DoubleCircle: {
        const double side = std::max(w, h) + (form == Form::Circle ? 24 : 34);
        return {.width = side, .height = side};
    }
    case Form::Diamond: {
        const double width = w + std::max(50.0, h * 1.6);
        return {.width = width, .height = (h / (1 - (w / width))) + 14};
    }
    case Form::Cylinder:
        return {.width = w + 32, .height = h + 38};
    case Form::Pill:
        return {.width = w + 38, .height = h + 20};
    case Form::Double:
        return {.width = w + 48, .height = h + 20};
    case Form::Hexagon:
    case Form::LeanLeft:
    case Form::LeanRight:
    case Form::Trapezoid:
    case Form::TrapezoidUp:
        return {.width = w + 56, .height = h + 20};
    case Form::Flag:
        return {.width = w + 42, .height = h + 20};
    default:
        return {.width = std::max(w + 32, 44.0), .height = h + 20};
    }
}

constexpr double lean = 14;

// How far the middle of a side is inside of the area
double inset(Form form) {
    return form == Form::LeanLeft || form == Form::LeanRight || form == Form::Trapezoid ||
                   form == Form::TrapezoidUp
               ? lean / 2
               : 0;
}

void draw(Painter& painter, Form form, const Label& label, DiagramPoint center, DiagramSize size) {
    const double l = center.x - (size.width / 2);
    const double r = center.x + (size.width / 2);
    const double t = center.y - (size.height / 2);
    const double b = center.y + (size.height / 2);
    const auto shape = [&](std::vector<DiagramPoint> points) {
        painter.shape(std::move(points), DiagramColor::Node, DiagramColor::Border);
    };
    const auto box = [&](DiagramSize area, double radius) {
        painter.rectangle(center, area, radius, DiagramColor::Node, DiagramColor::Border);
    };
    DiagramPoint middle = center;
    switch (form) {
    case Form::Box:
        box(size, 6);
        break;
    case Form::Round:
        box(size, 12);
        break;
    case Form::Pill:
    case Form::Circle:
        box(size, size.height);
        break;
    case Form::DoubleCircle:
        box(size, size.height);
        box({.width = size.width - 8, .height = size.height - 8}, size.height);
        break;
    case Form::Double:
        box(size, 4);
        painter.line({{l + 8, t}, {l + 8, b}}, 1.2, false, DiagramColor::Border);
        painter.line({{r - 8, t}, {r - 8, b}}, 1.2, false, DiagramColor::Border);
        break;
    case Form::Cylinder: {
        const double lid = 7;
        const auto arc = [&](double y, double from, double to) {
            std::vector<DiagramPoint> points;
            for (int i = 0; i <= 24; ++i) {
                const double angle = (from + ((to - from) * i / 24)) * std::numbers::pi;
                points.push_back({.x = center.x + (size.width / 2 * std::cos(angle)),
                                  .y = y + (lid * std::sin(angle))});
            }
            return points;
        };
        std::vector<DiagramPoint> outline = arc(t + lid, 1, 2);
        const std::vector<DiagramPoint> foot = arc(b - lid, 0, 1);
        outline.insert(outline.end(), foot.begin(), foot.end());
        shape(std::move(outline));
        painter.line(arc(t + lid, 0, 1), 1.2, false, DiagramColor::Border);
        middle.y += lid / 2;
        break;
    }
    case Form::Flag:
        // Not convex, so the notch is painted over.
        shape({{l, t}, {r, t}, {r, b}, {l, b}});
        painter.shape({{l - 1, t - 1}, {l + 12, center.y}, {l - 1, b + 1}}, DiagramColor::Paper,
                      DiagramColor::None);
        painter.line({{l, t}, {l + 12, center.y}, {l, b}}, 1.2, false, DiagramColor::Border);
        middle.x += 5;
        break;
    case Form::Diamond:
        shape({{center.x, t}, {r, center.y}, {center.x, b}, {l, center.y}});
        break;
    case Form::Hexagon:
        shape({{l + lean, t},
               {r - lean, t},
               {r, center.y},
               {r - lean, b},
               {l + lean, b},
               {l, center.y}});
        break;
    case Form::LeanRight:
        shape({{l + lean, t}, {r, t}, {r - lean, b}, {l, b}});
        break;
    case Form::LeanLeft:
        shape({{l, t}, {r - lean, t}, {r, b}, {l + lean, b}});
        break;
    case Form::Trapezoid:
        shape({{l + lean, t}, {r - lean, t}, {r, b}, {l, b}});
        break;
    case Form::TrapezoidUp:
        shape({{l, t}, {r, t}, {r - lean, b}, {l + lean, b}});
        break;
    }
    painter.label(label, middle);
}

class Flowchart {
public:
    explicit Flowchart(const MeasureText& measure) : painter_(measure) {}

    Result read(const std::vector<Line>& lines) {
        std::string_view first = lines.front().text;
        const std::size_t end = std::min(first.find(';'), first.size());
        std::string_view header = trim(first.substr(0, end));
        take_word(header);
        if (!header.empty()) {
            const auto direction = direction_of(header);
            if (!direction) {
                return fail(lines.front());
            }
            direction_ = *direction;
        }
        if (!statements(first.substr(std::min(end + 1, first.size())))) {
            return fail(lines.front());
        }
        for (const Line& line : lines | std::views::drop(1)) {
            if (!statements(line.text) || nodes_.size() > most_nodes ||
                edges_.size() > most_edges) {
                return fail(line);
            }
        }
        if (!groups_.empty()) {
            return fail(lines.back());
        }
        return draw_all();
    }

private:
    bool statements(std::string_view text) {
        while (!text.empty()) {
            const std::size_t end = std::min(end_of_statement(text), text.size());
            if (!statement(trim(text.substr(0, end)))) {
                return false;
            }
            text.remove_prefix(std::min(end + 1, text.size()));
        }
        return true;
    }

    // A ; that is not in a text, where it can end an entity
    static std::size_t end_of_statement(std::string_view text) {
        bool quoted = false;
        int depth = 0;
        for (std::size_t i = 0; i < text.size(); ++i) {
            const char c = text[i];
            if (c == '"') {
                quoted = !quoted;
            } else if (!quoted) {
                depth += c == '[' || c == '(' || c == '{' ? 1 : 0;
                depth -= c == ']' || c == ')' || c == '}' ? 1 : 0;
                if (c == ';' && depth <= 0) {
                    return i;
                }
            }
        }
        return std::string_view::npos;
    }

    bool statement(std::string_view text) {
        if (text.empty() || is_extra(text) || text.starts_with("class ")) {
            return true;
        }
        if (text == "end") {
            if (groups_.empty()) {
                return false;
            }
            groups_.pop_back();
            return true;
        }
        if (starts_with_word(text, "direction")) {
            take_word(text);
            const auto direction = direction_of(text);
            if (direction && !groups_.empty()) {
                places_[static_cast<std::size_t>(groups_.back())].direction = *direction;
            }
            return direction.has_value();
        }
        if (starts_with_word(text, "subgraph")) {
            take_word(text);
            return begin_group(text);
        }
        return chain(text);
    }

    bool begin_group(std::string_view text) {
        if (groups_.size() > 30) {
            return false;
        }
        std::string_view id = text;
        std::string_view title = text;
        const std::size_t bracket = find_plain(text, "[");
        if (bracket != std::string_view::npos && bracket > 0 && text.ends_with(']')) {
            id = trim(text.substr(0, bracket));
            title = text.substr(bracket + 1, text.size() - bracket - 2);
        }
        std::string name = plain_label(id);
        if (name.empty()) {
            name = " group " + std::to_string(nodes_.size());
        }
        const auto [found, fresh] = ids_.try_emplace(name, nodes_.size());
        const std::size_t index = found->second;
        if (fresh) {
            nodes_.push_back({.id = name});
            places_.emplace_back();
        }
        if (!places_[index].group) {
            places_[index].group = true;
            places_[index].parent = groups_.empty() ? -1 : groups_.back();
            places_[index].direction =
                groups_.empty() ? direction_
                                : places_[static_cast<std::size_t>(groups_.back())].direction;
        }
        nodes_[index].text = title;
        nodes_[index].named = true;
        groups_.push_back(static_cast<int>(index));
        return true;
    }

    // a & b --> c -- text --> d
    bool chain(std::string_view text) {
        std::vector<int> before;
        std::optional<FlowEdge> edge;
        while (true) {
            std::vector<int> now;
            do {
                const auto node = take_node(text);
                if (!node) {
                    return false;
                }
                now.push_back(*node);
                text = trim(text);
            } while (take(text, "&"));
            if (edge) {
                for (const int from : before) {
                    for (const int to : now) {
                        if (looks_.size() > most_edges) {
                            return false;
                        }
                        looks_.push_back(*edge);
                        edges_.push_back({.from = from, .to = to, .length = edge->length});
                    }
                }
            }
            if (text.empty()) {
                return true;
            }
            // The name of an edge, such as e1@-->
            const std::size_t name = text.find_first_not_of(
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_");
            if (name != std::string_view::npos && name > 0 && text[name] == '@') {
                text.remove_prefix(name + 1);
            }
            edge = take_edge(text);
            if (!edge) {
                return false;
            }
            before = std::move(now);
        }
    }

    std::optional<int> take_node(std::string_view& text) {
        text = trim(text);
        std::size_t end = 0;
        while (end < text.size() &&
               (is_word(text[end]) ||
                ((text[end] == '-' || text[end] == '.' || text[end] == '/' || text[end] == '#') &&
                 end > 0 && end + 1 < text.size() && is_word(text[end + 1])))) {
            ++end;
        }
        if (end == 0) {
            return {};
        }
        const std::string id(text.substr(0, end));
        text.remove_prefix(end);
        const auto [found, fresh] = ids_.try_emplace(id, nodes_.size());
        const std::size_t index = found->second;
        if (fresh) {
            nodes_.push_back({.id = id, .text = id});
            places_.emplace_back();
        }
        if (!places_[index].group && places_[index].parent < 0 && !groups_.empty()) {
            places_[index].parent = groups_.back();
        }
        if (take(text, "@{")) {
            const std::size_t close = find_plain(text, "}");
            if (close == std::string_view::npos) {
                return {};
            }
            read_settings(nodes_[index], text.substr(0, close));
            text.remove_prefix(close + 1);
        } else if (!text.empty() && std::string_view("[({>").contains(text[0]) &&
                   !take_text(nodes_[index], text)) {
            return {};
        }
        if (take(text, ":::")) {
            text.remove_prefix(
                static_cast<std::size_t>(std::ranges::find_if_not(text, is_word) - text.begin()));
        }
        return static_cast<int>(index);
    }

    static bool take_text(FlowNode& node, std::string_view& text) {
        const Bracket* best = nullptr;
        std::size_t best_end = 0;
        for (const Bracket& bracket : brackets) {
            if (!text.starts_with(bracket.begin) ||
                (best != nullptr && best->begin.size() >= bracket.begin.size() &&
                 best->begin != bracket.begin)) {
                continue;
            }
            const std::size_t end = find_plain(text.substr(bracket.begin.size()), bracket.end);
            if (end != std::string_view::npos && (best == nullptr || end < best_end)) {
                best = &bracket;
                best_end = end;
            }
        }
        if (best == nullptr) {
            return false;
        }
        node.text = text.substr(best->begin.size(), best_end);
        node.form = best->form;
        node.named = true;
        text.remove_prefix(best->begin.size() + best_end + best->end.size());
        return true;
    }

    // shape: diam, label: "…"
    static void read_settings(FlowNode& node, std::string_view text) {
        while (!text.empty()) {
            const std::size_t end = std::min(find_plain(text, ","), text.size());
            const std::string_view part = text.substr(0, end);
            text.remove_prefix(std::min(end + 1, text.size()));
            const std::size_t colon = part.find(':');
            if (colon == std::string_view::npos) {
                continue;
            }
            const std::string_view key = trim(part.substr(0, colon));
            const std::string value = plain_label(part.substr(colon + 1));
            if (key == "label") {
                node.text = value;
            } else if (key == "shape") {
                const auto* const found =
                    std::ranges::find(forms, value, &std::pair<std::string_view, Form>::first);
                node.form = found != forms.end() ? found->second : Form::Box;
            }
        }
    }

    Result draw_all() {
        std::vector<Label> labels;
        std::vector<bool> full(nodes_.size(), false);
        for (const Node& place : places_) {
            if (place.parent >= 0) {
                full[static_cast<std::size_t>(place.parent)] = true;
            }
        }
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            Node& place = places_[i];
            place.group = place.group && full[i];
            labels.push_back(read_label(nodes_[i].text, painter_.measure(), place.group));
            if (place.group) {
                place.header = labels[i].size.height + 4;
                place.least = labels[i].size.width + 30;
            } else {
                place.size = size_of(nodes_[i].form, labels[i]);
            }
        }
        std::vector<Label> texts;
        for (std::size_t i = 0; i < edges_.size(); ++i) {
            texts.push_back(read_label(looks_[i].text, painter_.measure()));
            if (!texts[i].lines.empty()) {
                edges_[i].label = {.width = texts[i].size.width + 12,
                                   .height = texts[i].size.height + 4};
            }
        }
        const DiagramSize size = lay_out(places_, edges_, direction_);
        // The groups around others come first.
        std::vector<std::pair<int, std::size_t>> groups;
        for (std::size_t i = 0; i < places_.size(); ++i) {
            if (places_[i].group) {
                int depth = 0;
                for (int at = places_[i].parent; at >= 0;
                     at = places_[static_cast<std::size_t>(at)].parent) {
                    ++depth;
                }
                groups.emplace_back(depth, i);
            }
        }
        std::ranges::sort(groups);
        for (const auto& [depth, i] : groups) {
            const Node& place = places_[i];
            painter_.rectangle(place.center, place.size, 12, DiagramColor::Group,
                               DiagramColor::Border);
            painter_.label(
                labels[i],
                {.x = place.center.x - (place.size.width / 2) + 14,
                 .y = place.center.y - (place.size.height / 2) + 8 + (labels[i].size.height / 2)},
                DiagramColor::Muted, Diagram::Align::Left);
        }
        for (std::size_t i = 0; i < edges_.size(); ++i) {
            if (!looks_[i].hidden) {
                meet(edges_[i].points.front(), edges_[i].from);
                meet(edges_[i].points.back(), edges_[i].to);
                painter_.edge(edges_[i].points, looks_[i].begin, looks_[i].end, looks_[i].width,
                              looks_[i].dashed);
            }
        }
        for (std::size_t i = 0; i < edges_.size(); ++i) {
            if (!looks_[i].hidden) {
                painter_.edge_label(texts[i], edges_[i].label_center);
            }
        }
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            if (!places_[i].group) {
                draw(painter_, nodes_[i].form, labels[i], places_[i].center, places_[i].size);
            }
        }
        return painter_.finish(size);
    }

    // An end at a side that leans goes a little further.
    void meet(DiagramPoint& end, int node) const {
        const Node& place = places_[static_cast<std::size_t>(node)];
        if (!place.group && std::abs(end.y - place.center.y) < 1) {
            end.x += (end.x < place.center.x ? 1 : -1) *
                     inset(nodes_[static_cast<std::size_t>(node)].form);
        }
    }

    Painter painter_;
    Direction direction_ = Direction::Down;
    std::map<std::string, std::size_t> ids_;
    std::vector<FlowNode> nodes_;
    std::vector<Node> places_; // of the nodes
    std::vector<FlowEdge> looks_;
    std::vector<Edge> edges_; // with the looks
    std::vector<int> groups_; // that are open
};

} // namespace

Result read_flowchart(const std::vector<Line>& lines, const MeasureText& measure) {
    return Flowchart(measure).read(lines);
}

} // namespace ord::diagram
