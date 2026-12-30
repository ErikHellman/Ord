// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/diagram/diagram.h"
#include "core/diagram/graph.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What the kinds of diagrams share
namespace ord::diagram {

inline constexpr std::size_t most_nodes = 600;
inline constexpr std::size_t most_edges = 1200;

struct Line {
    std::string_view text; // without spaces around it and without comments
    std::size_t number;    // from 1
};
std::vector<Line> lines_of(std::string_view source);

using Result = std::expected<Diagram, DiagramError>;
Result fail(const Line& line);

std::string_view trim(std::string_view text);
// Takes a word, which ends at a space, from the front.
std::string_view take_word(std::string_view& text);
bool take(std::string_view& text, std::string_view begin);
bool starts_with_word(std::string_view text, std::string_view word);
bool is_word(char c); // a part of a name

// Lines of a label. <br> begins a new one, and long ones break between words.
struct Label {
    std::vector<std::string> lines;
    std::vector<double> widths;
    DiagramSize size;
    double line_height = 0;
    bool bold = false;
};
Label read_label(std::string_view text, const MeasureText& measure, bool bold = false,
                 double most = 220);
std::string plain_label(std::string_view text); // without quotes and codes

enum class Head : std::uint8_t {
    None,
    Arrow,
    OpenArrow,
    Triangle, // hollow
    Diamond,
    HollowDiamond,
    Circle,
    Cross,
    One, // how many entities there are
    MaybeOne,
    Many,
    MaybeMany,
};

class Painter {
public:
    explicit Painter(const MeasureText& measure) : measure_(measure) {}

    void shape(std::vector<DiagramPoint> points, DiagramColor fill, DiagramColor stroke,
               double width = 1.2, bool dashed = false);
    void slice(std::vector<DiagramPoint> points, std::size_t color);
    void rectangle(DiagramPoint center, DiagramSize size, double radius, DiagramColor fill,
                   DiagramColor stroke, bool dashed = false);
    void line(std::vector<DiagramPoint> points, double width = 1.4, bool dashed = false,
              DiagramColor color = DiagramColor::Edge);
    void label(const Label& label, DiagramPoint center, DiagramColor color = DiagramColor::Text,
               Diagram::Align align = Diagram::Align::Center);
    // With the color of the page behind it, so that no line goes through it
    void edge_label(const Label& label, DiagramPoint center);
    // At the end of a line that comes from `from`
    void arrow(DiagramPoint from, DiagramPoint to, double size = 9,
               DiagramColor fill = DiagramColor::Edge);

    void edge(std::vector<DiagramPoint> points, Head begin, Head end, double width = 1.4,
              bool dashed = false);

    const MeasureText& measure() const { return measure_; }
    // Moves all by a margin.
    Diagram finish(DiagramSize size, double margin = 8);

private:
    void head(Head head, DiagramPoint from, DiagramPoint to);
    const MeasureText& measure_;
    Diagram diagram_;
};

std::vector<DiagramPoint> rounded_rectangle(DiagramPoint center, DiagramSize size, double radius);
// The line without its last part, for the head of an arrow
void shorten(std::vector<DiagramPoint>& line, double by);
DiagramPoint point_before_end(const std::vector<DiagramPoint>& line, double distance);

// "TB" and the others
std::optional<Direction> direction_of(std::string_view word);
// Something about colors, clicks or accessibility, which changes nothing here
bool is_extra(std::string_view text);

// A box with a title and lists of lines, for classes and entities
struct Box {
    Label over; // such as «interface»
    Label title;
    std::vector<std::vector<Label>> lists;
    DiagramSize size;
    void measure();
    void draw(Painter& painter, DiagramPoint center) const;
};

Result read_flowchart(const std::vector<Line>& lines, const MeasureText& measure);
Result read_sequence(const std::vector<Line>& lines, const MeasureText& measure);
Result read_states(const std::vector<Line>& lines, const MeasureText& measure);
Result read_classes(const std::vector<Line>& lines, const MeasureText& measure);
Result read_entities(const std::vector<Line>& lines, const MeasureText& measure);
Result read_pie(const std::vector<Line>& lines, const MeasureText& measure);
Result read_gantt(const std::vector<Line>& lines, const MeasureText& measure);

} // namespace ord::diagram
