// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/moment.h"
#include "core/page.h"

#include <chrono>
#include <format>
#include <string>

namespace ord {

// All texts of a page, with a line for each block and | between cells
inline std::string text_of(const Page& page) {
    std::string all;
    for (const PageBlock& block : page.blocks) {
        for (const auto& row : block.rows) {
            for (const PageCell& cell : row) {
                all += cell.text.text + "|";
            }
            all += "\n";
        }
        if (block.kind != PageBlock::Kind::Table) {
            all += block.text.text + "\n";
        }
    }
    return all;
}

inline DayWords test_words(const char* zone) {
    return {.day = [](std::chrono::local_days day) { return std::format("{:%F}", day); },
            .time = [](std::chrono::minutes time) { return std::format("{:%H:%M}", time); },
            .zone = find_zone(zone)};
}

} // namespace ord
