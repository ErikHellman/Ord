// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/page.h"
#include "fuzz.h"

#include <cstdint>

namespace fuzz {

inline void check_text(const ord::Page& page, const ord::PageText& text) {
    std::size_t at = 0;
    for (const ord::PageText::Run& run : text.runs) {
        check(run.begin == at && run.end > run.begin);
        at = run.end;
        const auto within = [](std::int32_t place, std::size_t size) {
            return place >= -1 && (place < 0 || static_cast<std::size_t>(place) < size);
        };
        check(within(run.style.link, page.links.size()));
        check(within(run.style.image, page.images.size()));
        check(within(run.style.family, page.families.size()));
    }
    check(at == text.text.size());
}

// What the app relies on
inline void check_page(const ord::Page& page) {
    for (std::size_t i = 0; i < page.containers.size(); ++i) {
        check(page.containers[i].parent < static_cast<std::int32_t>(i)); // no circles
    }
    for (const ord::PageBlock& block : page.blocks) {
        check(block.container < static_cast<std::int32_t>(page.containers.size()));
        check_text(page, block.text);
        for (const auto& row : block.rows) {
            for (const ord::PageCell& cell : row) {
                check(cell.span > 0);
                check_text(page, cell.text);
            }
        }
    }
}

} // namespace fuzz
