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

std::string_view media_format(std::string_view first) {
    const auto byte = [&](std::size_t at) {
        return at < first.size() ? static_cast<std::uint8_t>(first[at]) : std::uint8_t{0};
    };
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 17> signatures{{
        {"\x1A\x45\xDF\xA3"sv, "Matroska"},
        {"OggS\0"sv, "Ogg"},
        {"ID3\2"sv, "MP3"},
        {"ID3\3"sv, "MP3"},
        {"ID3\4"sv, "MP3"},
        {"fLaC\0"sv, "FLAC"},
        {"caff\0"sv, "CAF"},
        {"\x0B\x77"sv, "AC-3"},
        {".snd\0"sv, "AU"},
        {"\0\0\1\xBA"sv, "MPEG"},
        {"\0\0\1\xB3"sv, "MPEG"},
        {"\x30\x26\xB2\x75\x8E\x66\xCF\x11"sv, "Windows Media"},
        {"FLV\1"sv, "Flash Video"},
        {"#!AMR"sv, "AMR"},
        {"wvpk"sv, "WavPack"},
        {"MAC \0"sv, "Monkey's Audio"},
        {".RMF\0"sv, "RealMedia"},
    }};
    for (const auto& [signature, format] : signatures) {
        if (first.starts_with(signature)) {
            return format == "Matroska" && first.substr(0, 64).contains("webm") ? "WebM" : format;
        }
    }
    const std::string_view kind = first.substr(0, 12);
    if (kind.size() == 12) {
        const std::string_view inner = kind.substr(8);
        if (kind.starts_with("RIFF") || kind.starts_with("RF64")) {
            return inner == "WAVE" ? "WAV" : inner == "AVI " ? "AVI" : ""sv;
        }
        if (kind.starts_with("FORM") && (inner == "AIFF" || inner == "AIFC")) {
            return "AIFF";
        }
        const std::string_view box = kind.substr(4, 4);
        if (box == "ftyp") {
            return inner == "qt  "                      ? "QuickTime"
                   : inner == "M4A " || inner == "M4B " ? "AAC"
                                                        : "MPEG-4"sv;
        }
        if (byte(0) == 0 && (box == "moov" || box == "mdat" || box == "wide" || box == "skip" ||
                             box == "free" || box == "pnot")) {
            return "QuickTime";
        }
    }
    // A stream has packets of 188 bytes, or 192 with a time.
    for (const std::size_t extra : {0U, 4U}) {
        const std::size_t packet = 188 + extra;
        if (first.size() > extra + (3 * packet) && byte(extra) == 0x47 &&
            byte(extra + packet) == 0x47 && byte(extra + (2 * packet)) == 0x47 &&
            byte(extra + (3 * packet)) == 0x47) {
            return "MPEG-TS";
        }
    }
    if (byte(0) == 0xFF && first.size() > 4) {
        if ((byte(1) & 0xF6U) == 0xF0) {
            return "AAC"; // ADTS
        }
        const bool right = byte(1) != 0xFE && // the mark of UTF-16
                           (byte(1) & 0xE0U) == 0xE0 && (byte(1) & 0x18U) != 0x08 && // version
                           (byte(1) & 0x06U) != 0 &&                                 // layer
                           (byte(2) & 0xF0U) != 0xF0 && (byte(2) & 0xF0U) != 0 &&    // rate
                           (byte(2) & 0x0CU) != 0x0C;
        if (right) {
            return "MP3";
        }
    }
    return {};
}

bool is_pdf(std::string_view first) {
    return first.starts_with("%PDF-");
}

} // namespace ord
