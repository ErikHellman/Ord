// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/json_out.h"

#include "core/utf8.h"

#include <array>
#include <charconv>
#include <cmath>
#include <format>

namespace ord {

std::string json_string(std::string_view text) {
    std::string out = "\"";
    for (std::size_t i = 0; i < text.size();) {
        const auto [code, length] = utf8::decode(text, i);
        i += length;
        if (code == U'"' || code == U'\\') {
            out += '\\';
            out += static_cast<char>(code);
        } else if (code < 0x20) {
            out += std::format("\\u{:04x}", static_cast<unsigned>(code));
        } else {
            utf8::append(out, code);
        }
    }
    return out + '"';
}

std::string json_number(double number) {
    if (!std::isfinite(number)) {
        return "0";
    }
    std::array<char, 40> digits{};
    const auto [end, error] = std::to_chars(digits.data(), digits.data() + digits.size(), number);
    return {digits.data(), end};
}

} // namespace ord
