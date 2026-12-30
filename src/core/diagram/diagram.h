// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ord {

struct DiagramPoint {
    double x = 0;
    double y = 0;
    bool operator==(const DiagramPoint&) const = default;
};

struct DiagramSize {
    double width = 0;
    double height = 0;
};

// What the page has a color for
enum class DiagramColor : std::uint8_t {
    None,
    Paper, // the background of the page
    Node,
    Group, // the area around some nodes
    Note,
    Edge,
    Border,
    Text,
    Muted,
    Accent,
    Danger,
    Slice, // and `slice` says which one
};

// A diagram as shapes and texts, in the order in which they are drawn
struct Diagram {
    struct Shape {
        std::vector<DiagramPoint> points;
        bool closed = true;
        DiagramColor fill = DiagramColor::None;
        DiagramColor stroke = DiagramColor::None;
        double width = 1.2; // of the stroke
        bool dashed = false;
        std::uint8_t slice = 0;
    };
    enum class Align : std::uint8_t { Left, Center, Right };
    struct Label {
        std::string text; // one line
        DiagramPoint at;  // the middle of the line, at its begin, center or end
        Align align = Align::Center;
        DiagramColor color = DiagramColor::Text;
        bool bold = false;
        std::size_t after = 0; // how many shapes are below it
    };
    std::vector<Shape> shapes;
    std::vector<Label> labels;
    DiagramSize size;
};

struct DiagramError {
    std::size_t line = 0; // from 1. 0 if Ord does not know this kind of diagram.
};

// The size of one line of text
using MeasureText = std::function<DiagramSize(std::string_view line, bool bold)>;

// Reads the Mermaid language: flowcharts, sequences, states, classes, entities, pies and Gantt
// charts.
std::expected<Diagram, DiagramError> read_diagram(std::string_view source,
                                                  const MeasureText& measure);

} // namespace ord
