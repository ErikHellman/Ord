// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

// UTF-8 to UTF-16 conversion for text that may be invalid. Each maximal invalid
// sequence is one U+FFFD, and every function here agrees about that, so offsets
// can be mapped in both directions.
namespace ord::utf8 {

struct Decoded {
    char32_t code_point;
    std::size_t length; // bytes used, at least 1
};

// Decodes the code point that starts at `at`, which must be less than text.size().
Decoded decode(std::string_view text, std::size_t at) noexcept;

void append(std::string& out, char32_t code_point);

std::u16string to_utf16(std::string_view text);

// UTF-16 code units needed for `text`.
std::size_t utf16_length(std::string_view text) noexcept;

// Byte offset of the UTF-16 code unit `index`, clamped to text.size(). An index in
// the middle of a surrogate pair gives the start of that code point.
std::size_t byte_offset(std::string_view text, std::size_t index) noexcept;

} // namespace ord::utf8
