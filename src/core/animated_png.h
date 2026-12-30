// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ord {

// The frames of an animated PNG. Each one is a complete PNG file, for a reader that knows only
// still pictures.
struct AnimatedPng {
    struct Frame {
        std::string png;
        std::uint32_t x = 0;
        std::uint32_t y = 0;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        int delay_ms = 0;
        enum class After : std::uint8_t { Keep, Clear, Restore } after = After::Keep;
        bool blend = false; // over what is there, or else in its place
    };
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t plays = 0; // 0: without an end
    std::vector<Frame> frames;
};

// Nothing for a still or a broken PNG. A file that ends too early has the frames before that.
std::optional<AnimatedPng> read_animated_png(std::string_view file);

} // namespace ord
