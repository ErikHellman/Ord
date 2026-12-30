// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "theme.h"

#include "palettes.h"

#include <QGuiApplication>
#include <QWindow>

#include <algorithm>
#include <cmath>

#include <QQmlEngine>

namespace ord {
namespace {

// In the order of Token.
constexpr std::array names_of_themes{"honey", "matcha", "sakura", "tide", "lavender", "graphite"};
static_assert(names_of_themes.size() == palettes.size());

Theme* the_theme = nullptr;

} // namespace

Theme::Theme(bool dark) : dark_(dark), now_(palette()) {
    if (the_theme == nullptr) {
        the_theme = this;
    }
    fade_.setDuration(medium());
    fade_.setStartValue(0.0);
    fade_.setEndValue(1.0);
    connect(&fade_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        const double part = value.toDouble();
        const Palette& to = palette();
        for (std::size_t i = 0; i < token_count; ++i) {
            const QColor a = QColor::fromRgb(from_.colors.at(i));
            const QColor b = QColor::fromRgb(to.colors.at(i));
            const auto mix = [part](int x, int y) {
                return static_cast<int>(std::lround(x + ((y - x) * part)));
            };
            now_.colors.at(i) =
                qRgb(mix(a.red(), b.red()), mix(a.green(), b.green()), mix(a.blue(), b.blue()));
        }
        ++revision_;
        Q_EMIT changed();
    });
}

Theme::~Theme() {
    if (the_theme == this) {
        the_theme = nullptr;
    }
}

Theme* Theme::create(QQmlEngine* /*engine*/, QJSEngine* /*script*/) {
    QJSEngine::setObjectOwnership(the_theme, QJSEngine::CppOwnership);
    return the_theme;
}

const Theme* Theme::instance() {
    return the_theme;
}

std::span<const char* const> Theme::names() {
    return names_of_themes;
}

const Palette& Theme::palette() const {
    return palettes.at(name_).at((dark_ ? 1U : 0U) + (high_contrast_ ? 2U : 0U));
}

QList<QColor> Theme::syntax() const {
    QList<QColor> colors;
    for (auto i = static_cast<int>(Token::SynKeyword); i <= static_cast<int>(Token::SynEscape);
         ++i) {
        colors.append(color(static_cast<Token>(i)));
    }
    return colors;
}

void Theme::setDark(bool dark) {
    dark_ = dark;
    changePalette();
}

void Theme::setMotion(Motion motion) {
    if (motion != motion_) {
        motion_ = motion;
        fade_.setDuration(medium());
        Q_EMIT motionChanged();
    }
}

void Theme::setHighContrast(bool high) {
    if (high != high_contrast_) {
        high_contrast_ = high;
        Q_EMIT contrastChanged();
        changePalette();
    }
}

void Theme::setName(const QString& name) {
    const auto* const found = std::ranges::find_if(
        names_of_themes, [&](const char* known) { return name == QLatin1StringView(known); });
    name_ = found != names_of_themes.end()
                ? static_cast<std::size_t>(found - names_of_themes.begin())
                : 0;
    changePalette();
}

// All colors fade together. Before a window shows, they change at once.
void Theme::changePalette() {
    const bool fading = fade_.state() == QAbstractAnimation::Running;
    if (!fading && palette() == now_) {
        return;
    }
    const bool visible =
        std::ranges::any_of(QGuiApplication::topLevelWindows(),
                            [](const QWindow* window) { return window->isVisible(); });
    from_ = now_;
    fade_.stop();
    if (visible && fade_.duration() > 0) {
        fade_.start();
        return;
    }
    now_ = palette();
    ++revision_;
    Q_EMIT changed();
}

} // namespace ord
