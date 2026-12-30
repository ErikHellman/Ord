// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/diagram/diagram.h"

#include <vector>

namespace ord::diagram {

enum class Direction : std::uint8_t { Down, Up, Right, Left };

struct Node {
    DiagramSize size; // A group gets it from its nodes.
    int parent = -1;  // the group around it
    bool group = false;
    Direction direction = Direction::Down; // of a group
    double header = 0;                     // for the title of a group
    double least = 0;                      // width of a group
    DiagramPoint center;                   // the result
};

struct Edge {
    int from = 0;
    int to = 0;
    int length = 1;                   // in ranks
    DiagramSize label;                // empty if there is none
    std::vector<DiagramPoint> points; // the result, a smooth line from border to border
    DiagramPoint label_center;
};

// Gives each node a place, so that edges point in one direction and few of them cross. Returns the
// size of all.
DiagramSize lay_out(std::vector<Node>& nodes, std::vector<Edge>& edges, Direction direction);

} // namespace ord::diagram
