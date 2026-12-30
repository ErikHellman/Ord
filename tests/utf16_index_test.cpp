// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/utf16_index.h"

#include "core/text_buffer.h"
#include "core/utf8.h"

#include <gtest/gtest.h>

#include <random>
#include <string>

using ord::Text;
using ord::Utf16Index;

namespace {

// Compares with a count of the whole text.
void expect_right(const Utf16Index& index, const std::string& text, std::size_t step) {
    ASSERT_EQ(index.units(), ord::utf8::utf16_length(text));
    for (std::size_t unit = 0; unit <= index.units(); unit += step) {
        const std::size_t byte = ord::utf8::byte_offset(text, unit);
        ASSERT_EQ(index.byte_at(unit), byte) << unit;
        ASSERT_EQ(index.unit_at(byte), ord::utf8::utf16_length(text.substr(0, byte))) << byte;
    }
}

} // namespace

TEST(Utf16Index, CountsAnEmptyText) {
    Utf16Index index;
    index.update(Text(""));
    EXPECT_EQ(index.units(), 0U);
    EXPECT_EQ(index.unit_at(5), 0U);
    EXPECT_EQ(index.byte_at(5), 0U);
}

TEST(Utf16Index, CountsCharactersOfEachSize) {
    const std::string text = "aå€😀b";
    Utf16Index index;
    index.update(Text(text));
    expect_right(index, text, 1);
    EXPECT_EQ(index.unit_at(8), 3U); // inside of the face
    EXPECT_EQ(index.byte_at(4), 6U); // between its two units
    EXPECT_EQ(index.unit_at(99), 6U);
    EXPECT_EQ(index.byte_at(99), text.size());
}

TEST(Utf16Index, FindsPlacesInALongText) {
    std::string text;
    while (text.size() < 400'000) {
        text += "aå€😀b\n";
    }
    Utf16Index index;
    index.update(Text(text));
    expect_right(index, text, 997);
}

TEST(Utf16Index, CountsBytesThatAreNoCharacters) {
    std::string text;
    while (text.size() < 200'000) {
        text += "\x80\x80\x80\x80\x80\xE2\x82z\xF0\x9F\x98\xFF";
    }
    Utf16Index index;
    index.update(Text(text));
    expect_right(index, text, 101);
}

TEST(Utf16Index, StaysRightAfterEdits) {
    const std::vector<std::string> parts{"x",    "å",        "€\n", "😀",
                                         "\x80", "\xF0\x9F", "",    std::string(150'000, 'y')};
    std::mt19937 random(7); // NOLINT(cert-msc51-cpp): the same edits each time
    std::string text;
    while (text.size() < 300'000) {
        text += "aå€😀b\n";
    }
    Utf16Index index;
    index.update(Text(text));
    for (int i = 0; i < 60; ++i) {
        const std::size_t at = random() % (text.size() + 1);
        const std::size_t count =
            std::min<std::size_t>(random() % (i % 9 == 0 ? 200'000 : 9), text.size() - at);
        text.replace(at, count, parts[random() % parts.size()]);
        index.update(Text(text));
        expect_right(index, text, 4999);
    }
}
