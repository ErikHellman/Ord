// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/diagram/diagram.h"
#include "fuzz.h"

#include <cmath>
#include <string_view>

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view text(reinterpret_cast<const char*>(data), // NOLINT(*-reinterpret-cast)
                                size);
    const auto diagram = ord::read_diagram(text, [](std::string_view line, bool) {
        return ord::DiagramSize{.width = static_cast<double>(line.size()) * 8, .height = 18};
    });
    if (!diagram) {
        return 0;
    }
    fuzz::check(std::isfinite(diagram->size.width) && std::isfinite(diagram->size.height));
    for (const ord::Diagram::Shape& shape : diagram->shapes) {
        for (const ord::DiagramPoint point : shape.points) {
            fuzz::check(std::isfinite(point.x) && std::isfinite(point.y));
        }
    }
    std::size_t after = 0;
    for (const ord::Diagram::Label& label : diagram->labels) {
        fuzz::check(label.after >= after && label.after <= diagram->shapes.size());
        after = label.after;
    }
    return 0;
}
