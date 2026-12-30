// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "palettes.h"
#include "theme.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

namespace ord {
namespace {

double luminance(QRgb color) {
    const auto linear = [](int value) {
        const double c = value / 255.0;
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    return (0.2126 * linear(qRed(color))) + (0.7152 * linear(qGreen(color))) +
           (0.0722 * linear(qBlue(color)));
}

double contrast(QRgb a, QRgb b) {
    const double x = luminance(a);
    const double y = luminance(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

class Contrast : public testing::TestWithParam<std::tuple<std::size_t, std::size_t>> {
protected:
    const Palette& palette = palettes.at(std::get<0>(GetParam())).at(std::get<1>(GetParam()));
    bool high = std::get<1>(GetParam()) >= 2;

    void check(Token token, double least, std::initializer_list<Token> others) const {
        for (const Token other : others) {
            EXPECT_GE(contrast(palette.colors.at(static_cast<std::size_t>(token)),
                               palette.colors.at(static_cast<std::size_t>(other))),
                      least)
                << static_cast<int>(token) << " on " << static_cast<int>(other);
        }
    }
};

TEST_P(Contrast, IsEnoughOverAnyDesktop) {
    if (high) {
        return; // has no glass
    }
    const double part = std::get<1>(GetParam()) == 1 ? Theme::glass_dark : Theme::glass_light;
    const auto of = [&](Token token) { return palette.colors.at(static_cast<std::size_t>(token)); };
    const QRgb canvas = of(Token::Canvas);
    for (const int behind : {0, 255}) {
        const auto mix = [&](int own) {
            return static_cast<int>(std::lround((own * part) + (behind * (1 - part))));
        };
        const QRgb seen = qRgb(mix(qRed(canvas)), mix(qGreen(canvas)), mix(qBlue(canvas)));
        EXPECT_GE(contrast(of(Token::Fg), seen), 4.5);
        EXPECT_GE(contrast(of(Token::FgMuted), seen), 3); // symbols
    }
}

TEST_P(Contrast, IsEnoughToRead) {
    using enum Token;
    const double text = high ? 7 : 4.5;
    check(Fg, 7, {Canvas, Surface, Surface2, Surface3, Selection, CurrentLine, AccentSoft});
    check(FgMuted, text, {Canvas, Surface, Surface2});
    check(AccentInk, text, {Canvas, Surface, Surface2, AccentSoft});
    check(AccentFg, text, {Accent});
    check(Focus, high ? 4.5 : 3, {Surface, Surface2});
    check(Gutter, text, {Surface, CurrentLine});
    check(Danger, text, {Surface, Surface2});
    for (auto i = static_cast<std::size_t>(SynKeyword); i < token_count; ++i) {
        check(static_cast<Token>(i), text, {Surface, CurrentLine});
    }
}

INSTANTIATE_TEST_SUITE_P(Themes, Contrast,
                         testing::Combine(testing::Range(std::size_t{0}, palettes.size()),
                                          testing::Range(std::size_t{0}, std::size_t{4})));

TEST(Themes, ChangeAtOnceWithoutAWindow) {
    Theme theme(false);
    int changes = 0;
    QObject::connect(&theme, &Theme::changed, [&] { ++changes; });
    const QColor honey = theme.accent();
    theme.setName(QStringLiteral("tide"));
    EXPECT_NE(theme.accent(), honey);
    EXPECT_EQ(changes, 1);
    theme.setName(QStringLiteral("tide"));
    EXPECT_EQ(changes, 1);
    theme.setName(QStringLiteral("no such theme"));
    EXPECT_EQ(theme.accent(), honey);
    theme.setDark(true);
    EXPECT_LT(theme.surface().lightness(), 60);
}

} // namespace
} // namespace ord
