// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/font.h"
#include "fuzz.h"

#include <cmath>

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view bytes = fuzz::Input(data, size).rest();
    if (!ord::is_font(bytes)) {
        return -1;
    }
    const int count = ord::Font::count(bytes);
    if (count == 0) {
        return 0;
    }
    static_cast<void>(ord::Font::name_of(bytes, count - 1));
    const auto font = ord::Font::open(std::string(bytes), static_cast<int>(size) % count);
    if (font == nullptr) {
        return 0;
    }
    const ord::Font::Line line = font->lay_out(font->sample.empty() ? "AVfi" : font->sample);
    for (const auto& glyph : line.glyphs) {
        for (const auto& step : font->outline(glyph.number)) {
            fuzz::check(std::isfinite(step.x) && std::isfinite(step.y));
        }
        const auto picture = font->picture(glyph.number);
        fuzz::check(picture.pixels.size() == static_cast<std::size_t>(picture.width) * 4 *
                                                 static_cast<std::size_t>(picture.height));
    }
    return 0;
}
