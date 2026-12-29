// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/utf8.h"

#include <gtest/gtest.h>

using namespace std::string_view_literals;
namespace utf8 = ord::utf8;

TEST(Utf8, ConvertsValidText) {
    EXPECT_EQ(utf8::to_utf16(""), u"");
    EXPECT_EQ(utf8::to_utf16("aå€😀"), u"aå€😀");
    EXPECT_EQ(utf8::utf16_length("aå€😀"), 5U);
}

TEST(Utf8, ReplacesEachMaximalInvalidSequenceOnce) {
    EXPECT_EQ(utf8::to_utf16("a\x80z"), u"a\uFFFDz");                 // lone continuation
    EXPECT_EQ(utf8::to_utf16("\xE2\x82z"), u"\uFFFDz");               // truncated
    EXPECT_EQ(utf8::to_utf16("\xC0\xAF"), u"\uFFFD\uFFFD");           // overlong
    EXPECT_EQ(utf8::to_utf16("\xED\xA0\x80"), u"\uFFFD\uFFFD\uFFFD"); // surrogate
    EXPECT_EQ(utf8::to_utf16("\xF0\x9F\x98"), u"\uFFFD");             // truncated at the end
    EXPECT_EQ(utf8::to_utf16("\xFF"), u"\uFFFD");
    EXPECT_EQ(utf8::to_utf16("a\0b"sv), u"a\0b"sv);
}

TEST(Utf8, MapsUtf16IndexToByteOffset) {
    const auto text = "aå€😀b"sv; // bytes: 1 2 3 4 1
    EXPECT_EQ(utf8::byte_offset(text, 0), 0U);
    EXPECT_EQ(utf8::byte_offset(text, 1), 1U);
    EXPECT_EQ(utf8::byte_offset(text, 2), 3U);
    EXPECT_EQ(utf8::byte_offset(text, 3), 6U);
    EXPECT_EQ(utf8::byte_offset(text, 4), 6U); // inside the surrogate pair
    EXPECT_EQ(utf8::byte_offset(text, 5), 10U);
    EXPECT_EQ(utf8::byte_offset(text, 99), 11U);
}
