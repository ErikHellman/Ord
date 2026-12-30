// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/text.h"

#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <string_view>

namespace ord {

enum class Encoding : std::uint8_t { Utf8, Utf16Le, Utf16Be, Utf32Le, Utf32Be, Windows1252 };
enum class LineEnding : std::uint8_t { Lf, CrLf, Cr };

// How a text is stored in a file. In memory it is always UTF-8 with '\n'.
struct TextFormat {
    Encoding encoding = Encoding::Utf8;
    LineEnding line_ending = LineEnding::Lf;
    bool bom = false;
    bool operator==(const TextFormat&) const = default;
};

struct DecodedText {
    Text text;
    TextFormat format;
    // Has zero bytes and no encoding that explains them, so it is probably not text.
    bool binary = false;
};

// Finds the encoding (BOM, then UTF-32, UTF-16, UTF-8, then Windows Latin 1) and the line
// ending. encode() with the same format gives exactly the same bytes for every input:
//
// - Line breaks become '\n' only if all of them are the same. A file with mixed line breaks
//   keeps its '\r' characters in the text, and has the format Lf.
// - A lone UTF-16 surrogate is kept as its three-byte form, which utf8::decode shows as U+FFFD.
//
// Takes over the storage. UTF-8 with '\n' is not copied.
DecodedText decode_text(const std::shared_ptr<const char>& data, std::size_t size);

struct Unencodable {
    std::size_t offset; // of the first character that the encoding does not have
};

// Gives the bytes of the file to `sink` in parts, until it returns false.
std::expected<void, Unencodable> encode_text(const Text& text, TextFormat format,
                                             const std::function<bool(std::string_view)>& sink);

// Replaces "\r\n" and '\r' by '\n', for a text with mixed line breaks.
Text with_plain_line_breaks(const Text& text);

} // namespace ord
