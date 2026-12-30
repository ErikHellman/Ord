// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "theme_swatch.h"

#include "palettes.h"
#include "theme.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>

namespace ord {

ThemeSwatch::ThemeSwatch(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    connect(this, &ThemeSwatch::changed, this, [this] { update(); });
    if (const Theme* theme = Theme::instance()) {
        connect(theme, &Theme::changed, this, [this] { update(); }); // the contrast
    }
}

QStringList ThemeSwatch::themes() {
    QStringList names;
    for (const char* name : Theme::names()) {
        names.append(QLatin1StringView(name));
    }
    return names;
}

QString ThemeSwatch::titleOf(const QString& theme) {
    return theme.left(1).toUpper() + theme.mid(1);
}

void ThemeSwatch::paint(QPainter* painter) {
    const auto found = std::max<qsizetype>(0, themes().indexOf(theme_));
    const Theme* const now = Theme::instance();
    const std::size_t contrast = now != nullptr && now->highContrast() ? 2 : 0;
    const QRectF whole = boundingRect();
    QPainterPath shape;
    shape.addRoundedRect(whole, 12, 12);
    QPainterPath below;
    below.addPolygon(QPolygonF({whole.topRight(), whole.bottomRight(), whole.bottomLeft()}));
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    for (const std::size_t dark : {0U, 1U}) {
        const Palette& palette = palettes.at(static_cast<std::size_t>(found)).at(dark + contrast);
        const auto color = [&palette](Token token) {
            return QColor::fromRgb(palette.colors.at(static_cast<std::size_t>(token)));
        };
        painter->setClipPath(dark != 0 ? shape.intersected(below) : shape);
        painter->fillRect(whole, color(Token::Canvas));
        painter->fillRect(QRectF(whole.topLeft(), QSizeF(whole.width(), 9)), color(Token::Accent));
        painter->setBrush(color(Token::Surface));
        const QRectF paper = whole.adjusted(12, 18, 10, 10);
        painter->drawRoundedRect(paper, 8, 8);
        const std::array lines{std::pair(Token::SynKeyword, 0.45), std::pair(Token::Fg, 0.7),
                               std::pair(Token::SynString, 0.55)};
        double y = paper.top() + 9;
        for (const auto& [token, part] : lines) {
            painter->setBrush(color(token));
            painter->drawRoundedRect(QRectF(paper.left() + 9, y, (paper.width() - 28) * part, 4), 2,
                                     2);
            y += 10;
        }
    }
}

} // namespace ord
