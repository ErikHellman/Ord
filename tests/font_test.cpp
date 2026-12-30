// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/font.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <iterator>

using namespace ord;

namespace {

std::string nunito() {
    std::ifstream in(ORD_SAMPLES "/../assets/fonts/Nunito.ttf", std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

} // namespace

TEST(Fonts, SaysWhatItIs) {
    const std::string bytes = nunito();
    EXPECT_TRUE(is_font(bytes));
    ASSERT_GT(Font::count(bytes), 5); // it has styles from thin to black
    EXPECT_NE(Font::name_of(bytes, 0), Font::name_of(bytes, 5));
    const auto font = Font::open(bytes, 0);
    ASSERT_NE(font, nullptr);
    EXPECT_TRUE(font->family.starts_with("Nunito"));
    EXPECT_TRUE(font->version.starts_with("Version "));
    EXPECT_FALSE(font->designer.empty());
    EXPECT_TRUE(font->license.contains("SIL Open Font License"));
    EXPECT_TRUE(std::ranges::is_sorted(font->characters));
    EXPECT_TRUE(std::ranges::binary_search(font->characters, U'å'));
    EXPECT_FALSE(font->sample.empty());
}

TEST(Fonts, EachStyleHasItsOwnOutlines) {
    const std::string bytes = nunito();
    const auto thin = Font::open(bytes, 0);
    const auto black = Font::open(bytes, Font::count(bytes) - 1);
    ASSERT_TRUE(thin != nullptr && black != nullptr);
    EXPECT_NE(thin->style, black->style);
    EXPECT_LT(thin->lay_out("mmm").width, black->lay_out("mmm").width);
}

TEST(Fonts, LaysOutTextWithOutlines) {
    const auto font = Font::open(nunito(), 0);
    ASSERT_NE(font, nullptr);
    const Font::Line line = font->lay_out("Hi å");
    ASSERT_EQ(line.glyphs.size(), 4U);
    EXPECT_LT(line.glyphs[0].x, line.glyphs[1].x);
    EXPECT_GT(line.width, 1.0F);
    EXPECT_LT(line.width, 3.0F);
    const auto steps = font->outline(line.glyphs[0].number);
    ASSERT_FALSE(steps.empty());
    EXPECT_EQ(steps.front().kind, Font::Step::Kind::Move);
    const auto [low, high] = std::ranges::minmax(steps, {}, &Font::Step::y);
    EXPECT_NEAR(high.y, 0, 0.02); // on the line
    EXPECT_NEAR(low.y, -0.7, 0.1);
    EXPECT_TRUE(font->outline(line.glyphs[2].number).empty()); // a space
}

TEST(Fonts, DamagedFilesDoNoHarm) {
    const std::string whole = nunito();
    for (std::size_t size = 0; size < whole.size(); size += 1 + (size / 3)) {
        if (const auto font = Font::open(whole.substr(0, size), 0)) {
            const Font::Line line = font->lay_out("abc");
            for (const auto& glyph : line.glyphs) {
                static_cast<void>(font->outline(glyph.number));
            }
        }
    }
    EXPECT_EQ(Font::count("text"), 0);
}
