// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/utf8.h"

namespace ord::utf8 {
namespace {

constexpr char32_t replacement = 0xFFFD;

constexpr unsigned byte(std::string_view text, std::size_t at) {
    return static_cast<unsigned char>(text[at]);
}

constexpr std::size_t units(char32_t code_point) {
    return code_point >= 0x10000 ? 2 : 1;
}

} // namespace

Decoded decode(std::string_view text, std::size_t at) noexcept {
    const unsigned lead = byte(text, at);
    if (lead < 0x80) {
        return {.code_point = lead, .length = 1};
    }

    // Table 3-7 of the Unicode standard: only the second byte has special limits.
    std::size_t length = 0;
    unsigned low = 0x80;
    unsigned high = 0xBF;
    char32_t value = 0;
    if (lead >= 0xC2 && lead <= 0xDF) {
        length = 2;
        value = lead & 0x1FU;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
        length = 3;
        value = lead & 0x0FU;
        low = lead == 0xE0 ? 0xA0 : 0x80;
        high = lead == 0xED ? 0x9F : 0xBF;
    } else if (lead >= 0xF0 && lead <= 0xF4) {
        length = 4;
        value = lead & 0x07U;
        low = lead == 0xF0 ? 0x90 : 0x80;
        high = lead == 0xF4 ? 0x8F : 0xBF;
    } else {
        return {.code_point = replacement, .length = 1};
    }

    for (std::size_t i = 1; i < length; ++i) {
        if (at + i >= text.size() || byte(text, at + i) < low || byte(text, at + i) > high) {
            return {.code_point = replacement, .length = i};
        }
        value = (value << 6U) | (byte(text, at + i) & 0x3FU);
        low = 0x80;
        high = 0xBF;
    }
    return {.code_point = value, .length = length};
}

std::u16string to_utf16(std::string_view text) {
    std::u16string out;
    out.reserve(text.size());
    for (std::size_t at = 0; at < text.size();) {
        const auto [code_point, length] = decode(text, at);
        at += length;
        if (units(code_point) == 1) {
            out.push_back(static_cast<char16_t>(code_point));
        } else {
            const char32_t rest = code_point - 0x10000;
            out.push_back(static_cast<char16_t>(0xD800 + (rest >> 10U)));
            out.push_back(static_cast<char16_t>(0xDC00 + (rest & 0x3FFU)));
        }
    }
    return out;
}

std::size_t utf16_length(std::string_view text) noexcept {
    std::size_t count = 0;
    for (std::size_t at = 0; at < text.size();) {
        const auto [code_point, length] = decode(text, at);
        at += length;
        count += units(code_point);
    }
    return count;
}

std::size_t byte_offset(std::string_view text, std::size_t index) noexcept {
    std::size_t at = 0;
    std::size_t count = 0;
    while (at < text.size() && count < index) {
        const auto [code_point, length] = decode(text, at);
        count += units(code_point);
        if (count > index) {
            break;
        }
        at += length;
    }
    return at;
}

void append(std::string& out, char32_t code_point) {
    const auto put = [&](char32_t bits) { out.push_back(static_cast<char>(bits)); };
    if (code_point < 0x80U) {
        put(code_point);
    } else if (code_point < 0x800U) {
        put(0xC0U | (code_point >> 6U));
        put(0x80U | (code_point & 0x3FU));
    } else if (code_point < 0x10000U) {
        put(0xE0U | (code_point >> 12U));
        put(0x80U | ((code_point >> 6U) & 0x3FU));
        put(0x80U | (code_point & 0x3FU));
    } else {
        put(0xF0U | (code_point >> 18U));
        put(0x80U | ((code_point >> 12U) & 0x3FU));
        put(0x80U | ((code_point >> 6U) & 0x3FU));
        put(0x80U | (code_point & 0x3FU));
    }
}

} // namespace ord::utf8
