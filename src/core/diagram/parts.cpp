// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "parts.h"

#include "core/html.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace ord::diagram {

std::string_view trim(std::string_view text) {
    const std::size_t begin = text.find_first_not_of(" \t\r");
    return begin == std::string_view::npos
               ? std::string_view()
               : text.substr(begin, text.find_last_not_of(" \t\r") + 1 - begin);
}

std::vector<Line> lines_of(std::string_view source) {
    std::vector<Line> lines;
    std::size_t number = 0;
    bool front = false; // settings between --- lines
    while (!source.empty()) {
        const std::size_t end = std::min(source.find('\n'), source.size());
        std::string_view line = trim(source.substr(0, end));
        source.remove_prefix(std::min(end + 1, source.size()));
        ++number;
        if (line == "---" && lines.empty()) {
            front = !front;
            continue;
        }
        if (front || line.empty() || line.starts_with("%%")) {
            continue;
        }
        lines.push_back({.text = line, .number = number});
    }
    return lines;
}

Result fail(const Line& line) {
    return std::unexpected(DiagramError{.line = line.number});
}

bool is_word(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
           static_cast<unsigned char>(c) >= 0x80;
}

std::string_view take_word(std::string_view& text) {
    const std::size_t end = std::min(text.find_first_of(" \t"), text.size());
    const std::string_view word = text.substr(0, end);
    text = trim(text.substr(end));
    return word;
}

bool take(std::string_view& text, std::string_view begin) {
    if (!text.starts_with(begin)) {
        return false;
    }
    text.remove_prefix(begin.size());
    return true;
}

bool starts_with_word(std::string_view text, std::string_view word) {
    return text.starts_with(word) && (text.size() == word.size() || !is_word(text[word.size()]));
}

std::string plain_label(std::string_view text) {
    text = trim(text);
    if (text.size() > 1 && text.front() == '"' && text.back() == '"') {
        text = text.substr(1, text.size() - 2);
    }
    if (text.size() > 1 && text.front() == '`' && text.back() == '`') {
        text = text.substr(1, text.size() - 2);
    }
    // #quot; and #35; are entities here.
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const std::size_t end = text[i] == '#' ? text.find(';', i) : std::string_view::npos;
        const bool entity = end != std::string_view::npos && end > i + 1 && end < i + 12 &&
                            std::ranges::all_of(text.substr(i + 1, end - i - 1), is_word);
        if (entity) {
            result += text[i + 1] >= '0' && text[i + 1] <= '9' ? "&#" : "&";
        } else {
            result += text[i];
        }
    }
    return without_entities(result);
}

Label read_label(std::string_view text, const MeasureText& measure, bool bold, double most) {
    Label label{.bold = bold};
    label.line_height = measure("Ag", bold).height;
    std::string all;
    // Tags such as <b> have no meaning here.
    for (std::size_t i = 0; i < text.size(); ++i) {
        const std::size_t end = text[i] == '<' ? text.find('>', i) : std::string_view::npos;
        const std::string_view tag =
            end != std::string_view::npos ? text.substr(i + 1, end - i - 1) : std::string_view();
        if (tag.starts_with("br")) {
            all += '\n';
            i = end;
        } else if (tag == "b" || tag == "/b" || tag == "i" || tag == "/i" || tag == "u" ||
                   tag == "/u") {
            i = end;
        } else if (text.substr(i).starts_with("\\n")) {
            all += '\n';
            ++i;
        } else {
            all += text[i];
        }
    }
    all = plain_label(all);
    std::string_view rest = all;
    while (!rest.empty() && label.lines.size() < 100) {
        const std::size_t end = std::min(rest.find('\n'), rest.size());
        std::string_view words = trim(rest.substr(0, end));
        rest.remove_prefix(std::min(end + 1, rest.size()));
        std::string line;
        do {
            const std::string_view word = take_word(words);
            const std::string longer =
                line.empty() ? std::string(word) : line + " " + std::string(word);
            if (!line.empty() && measure(longer, bold).width > most) {
                label.lines.push_back(std::exchange(line, std::string(word)));
            } else {
                line = longer;
            }
        } while (!words.empty());
        label.lines.push_back(std::move(line));
    }
    for (const std::string& line : label.lines) {
        label.widths.push_back(measure(line, bold).width);
        label.size.width = std::max(label.size.width, label.widths.back());
    }
    label.size.height = label.line_height * static_cast<double>(label.lines.size());
    return label;
}

std::vector<DiagramPoint> rounded_rectangle(DiagramPoint center, DiagramSize size, double radius) {
    const double w = size.width / 2;
    const double h = size.height / 2;
    radius = std::min({radius, w, h});
    if (radius <= 0) {
        return {{center.x - w, center.y - h},
                {center.x + w, center.y - h},
                {center.x + w, center.y + h},
                {center.x - w, center.y + h}};
    }
    constexpr int steps = 8;
    static constexpr std::array<DiagramPoint, 4> sides{{{1, -1}, {1, 1}, {-1, 1}, {-1, -1}}};
    std::vector<DiagramPoint> points;
    for (int corner = 0; corner < 4; ++corner) {
        const DiagramPoint side = sides.at(static_cast<std::size_t>(corner));
        for (int i = 0; i <= steps; ++i) {
            const double angle =
                (corner - 1 + (static_cast<double>(i) / steps)) * std::numbers::pi / 2;
            points.push_back(
                {.x = center.x + (side.x * (w - radius)) + (radius * std::cos(angle)),
                 .y = center.y + (side.y * (h - radius)) + (radius * std::sin(angle))});
        }
    }
    return points;
}

DiagramPoint point_before_end(const std::vector<DiagramPoint>& line, double distance) {
    for (std::size_t i = line.size() - 1; i > 0; --i) {
        const DiagramPoint a = line[i - 1];
        const DiagramPoint b = line[i];
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        if (length >= distance && length > 0) {
            const double part = distance / length;
            return {.x = b.x + ((a.x - b.x) * part), .y = b.y + ((a.y - b.y) * part)};
        }
        distance -= length;
    }
    return line.front();
}

void shorten(std::vector<DiagramPoint>& line, double by) {
    if (line.size() < 2) {
        return;
    }
    const DiagramPoint end = point_before_end(line, by);
    while (line.size() > 1) {
        const DiagramPoint a = line[line.size() - 2];
        const DiagramPoint b = line.back();
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        line.pop_back();
        if (length >= by) {
            break;
        }
        by -= length;
    }
    line.push_back(end);
}

void Painter::shape(std::vector<DiagramPoint> points, DiagramColor fill, DiagramColor stroke,
                    double width, bool dashed) {
    diagram_.shapes.push_back({.points = std::move(points),
                               .fill = fill,
                               .stroke = stroke,
                               .width = width,
                               .dashed = dashed});
}

void Painter::slice(std::vector<DiagramPoint> points, std::size_t color) {
    diagram_.shapes.push_back({.points = std::move(points),
                               .fill = DiagramColor::Slice,
                               .stroke = DiagramColor::Paper,
                               .width = 1.5,
                               .slice = static_cast<std::uint8_t>(color % 250)});
}

void Painter::rectangle(DiagramPoint center, DiagramSize size, double radius, DiagramColor fill,
                        DiagramColor stroke, bool dashed) {
    shape(rounded_rectangle(center, size, radius), fill, stroke, 1.2, dashed);
}

void Painter::line(std::vector<DiagramPoint> points, double width, bool dashed,
                   DiagramColor color) {
    shape(std::move(points), DiagramColor::None, color, width, dashed);
    diagram_.shapes.back().closed = false;
}

void Painter::label(const Label& label, DiagramPoint center, DiagramColor color,
                    Diagram::Align align) {
    double y = center.y - (label.size.height / 2) + (label.line_height / 2);
    for (const std::string& line : label.lines) {
        if (!line.empty()) {
            diagram_.labels.push_back({.text = line,
                                       .at = {.x = center.x, .y = y},
                                       .align = align,
                                       .color = color,
                                       .bold = label.bold,
                                       .after = diagram_.shapes.size()});
        }
        y += label.line_height;
    }
}

void Painter::edge_label(const Label& label, DiagramPoint center) {
    if (label.lines.empty()) {
        return;
    }
    rectangle(center, {.width = label.size.width + 8, .height = label.size.height + 2}, 4,
              DiagramColor::Paper, DiagramColor::None);
    this->label(label, center, DiagramColor::Muted);
}

void Painter::arrow(DiagramPoint from, DiagramPoint to, double size, DiagramColor fill) {
    const double length = std::hypot(to.x - from.x, to.y - from.y);
    if (length <= 0) {
        return;
    }
    const DiagramPoint way{.x = (to.x - from.x) / length, .y = (to.y - from.y) / length};
    const DiagramPoint base{.x = to.x - (way.x * size), .y = to.y - (way.y * size)};
    const double half = size * 0.48;
    shape({to,
           {.x = base.x - (way.y * half), .y = base.y + (way.x * half)},
           {.x = base.x + (way.y * half), .y = base.y - (way.x * half)}},
          fill, DiagramColor::Edge, fill == DiagramColor::Edge ? 0.5 : 1.3);
}

void Painter::head(Head head, DiagramPoint from, DiagramPoint to) {
    const double length = std::hypot(to.x - from.x, to.y - from.y);
    if (length <= 0) {
        return;
    }
    const DiagramPoint way{.x = (to.x - from.x) / length, .y = (to.y - from.y) / length};
    // A point some way back from the end, and to the side
    const auto at = [&](double back, double side) {
        return DiagramPoint{.x = to.x - (way.x * back) - (way.y * side),
                            .y = to.y - (way.y * back) + (way.x * side)};
    };
    constexpr double width = 1.4;
    const auto bar = [&](double back) { line({at(back, -5), at(back, 5)}, width); };
    const auto ring = [&](double back, DiagramColor fill) {
        rectangle(at(back, 0), {.width = 8, .height = 8}, 4, fill, DiagramColor::Edge);
    };
    const auto foot = [&] {
        line({at(0, -6), at(10, 0), at(0, 6)}, width);
        line({at(10, 0), at(0, 0)}, width);
    };
    switch (head) {
    case Head::None:
        break;
    case Head::Arrow:
        arrow(from, to);
        break;
    case Head::OpenArrow:
        line({at(9, -5), at(0, 0), at(9, 5)}, width);
        break;
    case Head::Triangle:
        arrow(from, to, 13, DiagramColor::Paper);
        break;
    case Head::Diamond:
    case Head::HollowDiamond:
        shape({at(0, 0), at(8, 5), at(16, 0), at(8, -5)},
              head == Head::Diamond ? DiagramColor::Edge : DiagramColor::Paper, DiagramColor::Edge);
        break;
    case Head::Circle:
        ring(4, DiagramColor::Edge);
        break;
    case Head::Cross:
        line({at(0, -4), at(8, 4)}, 1.8);
        line({at(0, 4), at(8, -4)}, 1.8);
        break;
    case Head::One:
        bar(6);
        bar(10);
        break;
    case Head::MaybeOne:
        bar(6);
        ring(14, DiagramColor::Paper);
        break;
    case Head::Many:
        foot();
        bar(13);
        break;
    case Head::MaybeMany:
        foot();
        ring(15, DiagramColor::Paper);
        break;
    }
}

void Painter::edge(std::vector<DiagramPoint> points, Head begin, Head end, double width,
                   bool dashed) {
    if (points.size() < 2) {
        return;
    }
    const DiagramPoint last = points.back();
    const DiagramPoint before_last = point_before_end(points, 12);
    // The line does not go through a head that has an area.
    const auto cut = [](Head head) {
        switch (head) {
        case Head::Arrow:
            return 7.0;
        case Head::Triangle:
            return 13.0;
        case Head::Diamond:
        case Head::HollowDiamond:
            return 15.0;
        case Head::Circle:
            return 7.0;
        case Head::Cross:
            return 4.0;
        default:
            return 0.0;
        }
    };
    std::vector<DiagramPoint> back = points;
    std::ranges::reverse(back);
    const DiagramPoint first = back.back();
    const DiagramPoint after_first = point_before_end(back, 12);
    shorten(back, cut(begin));
    std::ranges::reverse(back);
    shorten(back, cut(end));
    line(std::move(back), width, dashed);
    head(begin, after_first, first);
    head(end, before_last, last);
}

std::optional<Direction> direction_of(std::string_view word) {
    if (word == "TB" || word == "TD" || word == "v") {
        return Direction::Down;
    }
    if (word == "BT" || word == "^") {
        return Direction::Up;
    }
    if (word == "LR" || word == ">") {
        return Direction::Right;
    }
    if (word == "RL" || word == "<") {
        return Direction::Left;
    }
    return {};
}

bool is_extra(std::string_view text) {
    static constexpr std::array words{"style",    "classDef", "linkStyle", "click",    "cssClass",
                                      "callback", "link",     "accTitle",  "accDescr", "href"};
    return std::ranges::any_of(words, [text](std::string_view word) {
        return text.starts_with(word) && text.size() > word.size() &&
               (text[word.size()] == ' ' || text[word.size()] == ':');
    });
}

namespace {
constexpr double box_side = 14;
constexpr double box_row = 7;
} // namespace

void Box::measure() {
    size = {.width = std::max({title.size.width, over.size.width, 70.0}),
            .height = title.size.height + over.size.height + (2 * box_row)};
    for (const std::vector<Label>& list : lists) {
        size.height += 2 * box_row;
        for (const Label& label : list) {
            size.width = std::max(size.width, label.size.width);
            size.height += label.size.height;
        }
    }
    size.width += 2 * box_side;
}

void Box::draw(Painter& painter, DiagramPoint center) const {
    painter.rectangle(center, size, 8, DiagramColor::Node, DiagramColor::Border);
    const double left = center.x - (size.width / 2);
    double y = center.y - (size.height / 2) + box_row;
    painter.label(over, {.x = center.x, .y = y + (over.size.height / 2)}, DiagramColor::Muted);
    y += over.size.height;
    painter.label(title, {.x = center.x, .y = y + (title.size.height / 2)});
    y += title.size.height + box_row;
    for (const std::vector<Label>& list : lists) {
        painter.line({{left, y}, {left + size.width, y}}, 1, false, DiagramColor::Border);
        y += box_row;
        for (const Label& label : list) {
            painter.label(label, {.x = left + box_side, .y = y + (label.size.height / 2)},
                          DiagramColor::Text, Diagram::Align::Left);
            y += label.size.height;
        }
        y += box_row;
    }
}

Diagram Painter::finish(DiagramSize size, double margin) {
    // Some parts can be a little outside, such as a note at the first line.
    double left = 0;
    double top = 0;
    for (const Diagram::Shape& shape : diagram_.shapes) {
        for (const DiagramPoint point : shape.points) {
            left = std::min(left, point.x);
            top = std::min(top, point.y);
            size.width = std::max(size.width, point.x);
            size.height = std::max(size.height, point.y);
        }
    }
    for (Diagram::Shape& shape : diagram_.shapes) {
        for (DiagramPoint& point : shape.points) {
            point.x += margin - left;
            point.y += margin - top;
        }
    }
    for (Diagram::Label& label : diagram_.labels) {
        label.at.x += margin - left;
        label.at.y += margin - top;
    }
    diagram_.size = {.width = size.width - left + (2 * margin),
                     .height = size.height - top + (2 * margin)};
    return std::move(diagram_);
}

} // namespace ord::diagram

namespace ord {

std::expected<Diagram, DiagramError> read_diagram(std::string_view source,
                                                  const MeasureText& measure) {
    using namespace diagram;
    const std::vector<Line> lines = lines_of(source);
    if (lines.empty() || source.size() > 200'000) {
        return std::unexpected(DiagramError{});
    }
    std::string_view first = lines.front().text;
    if (first.ends_with(';')) {
        first.remove_suffix(1);
    }
    std::string_view rest = first;
    const std::string_view kind = take_word(rest);
    using Read = Result (*)(const std::vector<Line>&, const MeasureText&);
    static constexpr std::array<std::pair<std::string_view, Read>, 11> kinds{
        {{"graph", read_flowchart},
         {"flowchart", read_flowchart},
         {"flowchart-elk", read_flowchart},
         {"sequenceDiagram", read_sequence},
         {"stateDiagram", read_states},
         {"stateDiagram-v2", read_states},
         {"classDiagram", read_classes},
         {"classDiagram-v2", read_classes},
         {"erDiagram", read_entities},
         {"pie", read_pie},
         {"gantt", read_gantt}}};
    const auto* const found =
        std::ranges::find(kinds, kind, &std::pair<std::string_view, Read>::first);
    return found != kinds.end() ? found->second(lines, measure) : std::unexpected(DiagramError{});
}

} // namespace ord
