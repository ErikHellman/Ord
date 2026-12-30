// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "theme.h"

#include <QQmlEngine>

namespace ord {
namespace {

// In the order of Token.
constexpr Palette honey_light{{
    0xFFF5EEE1, // canvas
    0xFFFFFCF6, // surface
    0xFFF2E8D6, // surface2
    0xFFEADCC4, // surface3
    0xFFE8DAC3, // line
    0xFF3B2A2F, // fg
    0xFF76615A, // fgMuted
    0xFFE09A2D, // accent
    0xFF2A1A08, // accentFg
    0xFF995A05, // accentInk
    0xFFFBE7C2, // accentSoft
    0xFFB8700E, // focus
    0xFFC2412D, // danger
    0xFFC2381C, // dangerFill
    0xFF357A4E, // ok
    0xFFF6D9A0, // selection
    0xFFFAF3E6, // currentLine
    0xFF7F6A5F, // gutter
}};
constexpr Palette honey_dark{{
    0xFF16120E, // canvas
    0xFF251F18, // surface
    0xFF30281F, // surface2
    0xFF3B3127, // surface3
    0xFF3A3027, // line
    0xFFF6ECE0, // fg
    0xFFB5A492, // fgMuted
    0xFFF2A93B, // accent
    0xFF2A1A08, // accentFg
    0xFFF5B656, // accentInk
    0xFF47331A, // accentSoft
    0xFFF2A93B, // focus
    0xFFFF8A70, // danger
    0xFFC8432A, // dangerFill
    0xFF7FD09A, // ok
    0xFF5C4220, // selection
    0xFF2C251D, // currentLine
    0xFF9C8B7C, // gutter
}};

Theme* the_theme = nullptr;

} // namespace

Theme::Theme(bool dark) : dark_(dark) {
    the_theme = this;
}

Theme::~Theme() {
    the_theme = nullptr;
}

Theme* Theme::create(QQmlEngine* /*engine*/, QJSEngine* /*script*/) {
    QJSEngine::setObjectOwnership(the_theme, QJSEngine::CppOwnership);
    return the_theme;
}

void Theme::setDark(bool dark) {
    if (dark != dark_) {
        dark_ = dark;
        Q_EMIT changed();
    }
}

QColor Theme::color(Token token) const {
    const Palette& palette = dark_ ? honey_dark : honey_light;
    return QColor::fromRgb(palette.colors.at(static_cast<std::size_t>(token)));
}

} // namespace ord
