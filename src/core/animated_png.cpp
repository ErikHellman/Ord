// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "animated_png.h"

#include <array>

namespace ord {
namespace {

using namespace std::string_view_literals;

constexpr auto signature = "\x89PNG\r\n\x1a\n"sv;
constexpr std::size_t most_frames = 10'000;
constexpr std::size_t most_output = 512'000'000; // of all frames together

std::uint32_t number(std::string_view bytes, std::size_t at) {
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        value = (value << 8U) | static_cast<std::uint8_t>(bytes[at + i]);
    }
    return value;
}

void put_number(std::string& to, std::uint32_t value) {
    for (const unsigned shift : {24U, 16U, 8U, 0U}) {
        to += static_cast<char>((value >> shift) & 0xFFU);
    }
}

std::uint32_t checksum(std::string_view bytes) {
    static constexpr auto table = [] {
        std::array<std::uint32_t, 256> all{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t value = i;
            for (int bit = 0; bit < 8; ++bit) {
                value = (value & 1U) != 0 ? 0xEDB88320U ^ (value >> 1U) : value >> 1U;
            }
            all[i] = value;
        }
        return all;
    }();
    std::uint32_t value = 0xFFFFFFFFU;
    for (const char byte : bytes) {
        value = table[(value ^ static_cast<std::uint8_t>(byte)) & 0xFFU] ^ (value >> 8U);
    }
    return ~value;
}

void put_chunk(std::string& to, std::string_view type, std::string_view content) {
    put_number(to, static_cast<std::uint32_t>(content.size()));
    const std::size_t begin = to.size();
    to += type;
    to += content;
    put_number(to, checksum(std::string_view(to).substr(begin)));
}

} // namespace

std::optional<AnimatedPng> read_animated_png(std::string_view file) {
    if (!file.starts_with(signature)) {
        return {};
    }
    AnimatedPng result;
    std::string_view header; // IHDR
    std::string shared;      // the chunks that all frames need, such as the palette
    std::optional<AnimatedPng::Frame> frame;
    std::string content; // of the frame
    std::size_t output = 0;
    bool animated = false;
    const auto finish = [&] {
        if (frame && !content.empty()) {
            std::string& png = frame->png;
            png = signature;
            std::string own;
            put_number(own, frame->width);
            put_number(own, frame->height);
            own += header.substr(8);
            put_chunk(png, "IHDR", own);
            png += shared;
            put_chunk(png, "IDAT", content);
            put_chunk(png, "IEND", {});
            output += png.size();
            result.frames.push_back(std::move(*frame));
        }
        frame.reset();
        content.clear();
    };
    std::size_t at = signature.size();
    while (at + 12 <= file.size() && result.frames.size() < most_frames && output < most_output) {
        const std::size_t length = number(file, at);
        const std::string_view type = file.substr(at + 4, 4);
        if (length > file.size() - at - 12) {
            break;
        }
        const std::string_view body = file.substr(at + 8, length);
        const std::string_view whole = file.substr(at, length + 12);
        at += length + 12;
        if (type == "IHDR") {
            if (length != 13 || !header.empty()) {
                return {};
            }
            header = body;
            result.width = number(body, 0);
            result.height = number(body, 4);
        } else if (header.empty()) {
            return {};
        } else if (type == "acTL" && length == 8) {
            animated = true;
            result.plays = number(body, 4);
        } else if (type == "fcTL" && length == 26) {
            finish();
            frame = AnimatedPng::Frame{.png = {},
                                       .x = number(body, 12),
                                       .y = number(body, 16),
                                       .width = number(body, 4),
                                       .height = number(body, 8)};
            const auto part =
                static_cast<std::uint8_t>(body[20]) * 256 + static_cast<std::uint8_t>(body[21]);
            const auto of =
                static_cast<std::uint8_t>(body[22]) * 256 + static_cast<std::uint8_t>(body[23]);
            frame->delay_ms = part * 1000 / (of == 0 ? 100 : of);
            frame->after = body[24] == 1   ? AnimatedPng::Frame::After::Clear
                           : body[24] == 2 ? AnimatedPng::Frame::After::Restore
                                           : AnimatedPng::Frame::After::Keep;
            frame->blend = body[25] == 1;
            if (std::uint64_t{frame->x} + frame->width > result.width ||
                std::uint64_t{frame->y} + frame->height > result.height || frame->width == 0 ||
                frame->height == 0) {
                return {};
            }
        } else if (type == "IDAT") {
            if (!animated) {
                return {}; // the animation must be announced before the picture
            }
            content += body; // a still picture for others, if no frame has begun
            if (!frame) {
                content.clear();
            }
        } else if (type == "fdAT" && length > 4) {
            content += body.substr(4);
        } else if (type == "IEND") {
            break;
        } else if (result.frames.empty() && content.empty() &&
                   (type == "PLTE" || type == "tRNS" || type == "gAMA" || type == "cHRM" ||
                    type == "sRGB" || type == "iCCP")) {
            shared += whole;
        }
    }
    finish();
    if (!animated || result.frames.empty()) {
        return {};
    }
    return result;
}

} // namespace ord
