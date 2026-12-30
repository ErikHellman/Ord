// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/encoding.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <string>

namespace ord {
namespace {

using namespace std::string_literals;

DecodedText decode(const std::string& bytes) {
    const auto holder = std::make_shared<const std::string>(bytes);
    return decode_text(std::shared_ptr<const char>(holder, holder->data()), holder->size());
}

std::string encode(const Text& text, TextFormat format) {
    std::string out;
    const auto result = encode_text(text, format, [&](std::string_view part) {
        out.append(part);
        return true;
    });
    return result ? out : "unencodable at " + std::to_string(result.error().offset);
}

void expect(const std::string& bytes, const std::string& text, TextFormat format) {
    const DecodedText decoded = decode(bytes);
    EXPECT_EQ(decoded.text.str(), text);
    EXPECT_EQ(decoded.format.encoding, format.encoding);
    EXPECT_EQ(decoded.format.line_ending, format.line_ending);
    EXPECT_EQ(decoded.format.bom, format.bom);
    EXPECT_FALSE(decoded.binary);
    EXPECT_EQ(encode(decoded.text, decoded.format), bytes);
}

TEST(Encoding, ReadsUtf8) {
    expect("", "", {});
    expect("Grüße 🍯\n", "Grüße 🍯\n", {});
    expect("\xEF\xBB\xBFhi", "hi", {.bom = true});
}

TEST(Encoding, ReadsUtf16AndUtf32WithAndWithoutMark) {
    expect("\xFF\xFEh\0i\0"s, "hi", {.encoding = Encoding::Utf16Le, .bom = true});
    expect("\xFE\xFF\0h\0i"s, "hi", {.encoding = Encoding::Utf16Be, .bom = true});
    expect("h\0e\0l\0l\0o\0\n\0"s, "hello\n", {.encoding = Encoding::Utf16Le});
    expect("\0h\0e\0l\0l\0o\0\n"s, "hello\n", {.encoding = Encoding::Utf16Be});
    expect("\xFF\xFE\0\0h\0\0\0"s, "h", {.encoding = Encoding::Utf32Le, .bom = true});
    expect("h\0\0\0i\0\0\0"s, "hi", {.encoding = Encoding::Utf32Le});
    expect("\0\0\0h\0\0\0i"s, "hi", {.encoding = Encoding::Utf32Be});
    // A character outside of the first plane is a pair.
    expect("\xFF\xFE\x3C\xD8\x6F\xDF"s, "🍯", {.encoding = Encoding::Utf16Le, .bom = true});
}

TEST(Encoding, ReadsWindowsLatin1) {
    expect("Gr\xFC\xDF"
           "e \x80 \x81",
           "Grüße € \u0081", {.encoding = Encoding::Windows1252});
}

TEST(Encoding, KeepsLineEndings) {
    expect("a\r\nb\r\n", "a\nb\n", {.line_ending = LineEnding::CrLf});
    expect("a\rb\r", "a\nb\n", {.line_ending = LineEnding::Cr});
    expect("a\0\r\0\n\0b\0"s, "a\nb",
           {.encoding = Encoding::Utf16Le, .line_ending = LineEnding::CrLf});
}

TEST(Encoding, KeepsMixedLineEndingsInTheText) {
    for (const char* mixed :
         {"a\r\nb\nc", "a\nb\r\nc", "a\rb\nc", "a\r\nb\rc", "a\r\n\r", "\r\r\n"}) {
        expect(mixed, mixed, {});
    }
    EXPECT_EQ(with_plain_line_breaks(Text("a\r\nb\rc\nd\r")).str(), "a\nb\nc\nd\n");
}

TEST(Encoding, SaysThatAFileIsNotText) {
    EXPECT_TRUE(decode("\x7F"
                       "ELF\x02\x01\x01\0\0\0\0\0\0\0\0\0\x03\0"s)
                    .binary);
    EXPECT_FALSE(decode("plain").binary);
}

TEST(Encoding, SaysWhichCharacterCannotBeStored) {
    const TextFormat latin{.encoding = Encoding::Windows1252};
    EXPECT_EQ(encode(Text("Grüße €"), latin), "Gr\xFC\xDF"
                                              "e \x80");
    EXPECT_EQ(encode(Text("ab🍯"), latin), "unencodable at 2");
}

TEST(Encoding, KeepsCharactersThatAreSplitBetweenPieces) {
    std::string long_text;
    while (long_text.size() < 3 * Text::max_piece) {
        long_text += "é🍯x\n";
    }
    for (const Encoding encoding : {Encoding::Utf8, Encoding::Utf16Be, Encoding::Utf32Le}) {
        const TextFormat format{.encoding = encoding, .line_ending = LineEnding::CrLf, .bom = true};
        const DecodedText decoded = decode(encode(Text(long_text), format));
        EXPECT_EQ(decoded.text.str(), long_text);
        EXPECT_EQ(decoded.format, format);
    }
}

TEST(Encoding, GivesBackTheSameBytesForAnyInput) {
    std::minstd_rand random(7);
    // Bytes that are parts of marks, characters, line breaks and surrogates.
    const std::string alphabet = "a\0\n\r\xFF\xFE\xEF\xBB\xBF\xC3\xA9\xD8\xDC\xF0\x9F\x80"s;
    for (int round = 0; round < 50'000; ++round) {
        std::string bytes(random() % 12, ' ');
        std::ranges::generate(bytes, [&] { return alphabet[random() % alphabet.size()]; });
        const DecodedText decoded = decode(bytes);
        ASSERT_EQ(encode(decoded.text, decoded.format), bytes) << testing::PrintToString(bytes);
    }
}

} // namespace
} // namespace ord
