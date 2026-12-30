// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "file_kind.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

namespace ord {
namespace {

using namespace std::string_view_literals;

// The brand of a file in the ISO container, which also movies use
std::string_view container_format(std::string_view first) {
    if (first.size() < 16 || first.substr(4, 4) != "ftyp") {
        return {};
    }
    const auto length = (std::size_t{static_cast<std::uint8_t>(first[2])} << 8U) |
                        static_cast<std::uint8_t>(first[3]);
    const std::string_view box = first.substr(0, std::min(length, first.size()));
    const auto has = [&](std::string_view brand) {
        for (std::size_t at = 8; at + 4 <= box.size(); at += at == 8 ? 8 : 4) {
            if (box.substr(at, 4) == brand) {
                return true;
            }
        }
        return false;
    };
    if (has("avif") || has("avis")) {
        return "avif";
    }
    const std::array heif{"heic"sv, "heix"sv, "heim"sv, "heis"sv, "mif1"sv, "msf1"sv};
    // Movies of cameras can name a picture brand too, but not as the first one.
    return std::ranges::contains(heif, first.substr(8, 4)) ? "heif" : ""sv;
}

} // namespace

std::string_view picture_format(std::string_view first) {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 17> signatures{{
        {"\x89PNG\r\n\x1a\n"sv, "png"},
        {"\xFF\xD8\xFF"sv, "jpeg"},
        {"GIF87a"sv, "gif"},
        {"GIF89a"sv, "gif"},
        {"II*\0"sv, "tiff"},
        {"MM\0*"sv, "tiff"},
        {"II+\0"sv, "tiff"},
        {"MM\0+"sv, "tiff"},
        {"icns\0"sv, "icns"},
        {"\xFF\x0A"sv, "jxl"},
        {"\0\0\0\x0CJXL "sv, "jxl"},
        {"\0\0\0\x0CjP  "sv, "jp2"},
        {"8BPS\0"sv, "psd"},
        {"v/1\x01"sv, "exr"},
        {"qoif"sv, "qoi"},
        {"DDS |\0"sv, "dds"},
        {"gimp xcf "sv, "xcf"},
    }};
    for (const auto& [signature, format] : signatures) {
        if (first.starts_with(signature)) {
            return format;
        }
    }
    if (first.starts_with("RIFF") && first.substr(0, 12).ends_with("WEBP")) {
        return "webp";
    }
    if (first.size() > 26 && first.starts_with("BM") && first.substr(6, 4) == "\0\0\0\0"sv) {
        return "bmp";
    }
    // An icon has a count, and then a zero in its first entry.
    if (first.size() > 22 && first.starts_with("\0\0\1\0"sv) && first[4] != 0 && first[5] == 0 &&
        first[9] == 0) {
        return "ico";
    }
    return container_format(first);
}

bool is_pdf(std::string_view first) {
    return first.starts_with("%PDF-");
}

} // namespace ord
