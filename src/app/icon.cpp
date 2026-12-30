// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "icon.h"

#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QSGImageNode>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace ord {
namespace {

// Lines on a grid of 16 by 16. A line has points; a negative x starts a new line.
constexpr double next = -1;

struct Drawing {
    const char* name;
    std::span<const double> points;
};

template <int... Tenths>
constexpr std::array<double, sizeof...(Tenths)> lines{
    (Tenths < 0 ? next : static_cast<double>(Tenths) / 10)...};

constexpr std::array drawings{
    Drawing{"plus", lines<80, 30, 80, 130, -1, 30, 80, 130, 80>},
    Drawing{"close", lines<45, 45, 115, 115, -1, 115, 45, 45, 115>},
    Drawing{"check", lines<30, 85, 65, 120, 130, 45>},
    // An arrow into a tray
    Drawing{"save", lines<80, 25, 80, 95, -1, 50, 67, 80, 97, 110, 67, -1, 30, 100, 30, 130, 130,
                          130, 130, 100>},
    Drawing{"spinner", lines<80, 30, 99, 34, 115, 45, 126, 61, 130, 80, 126, 99, 115, 115, 99, 126,
                             80, 130, 61, 126, 45, 115, 34, 99, 30, 80>},
    // A sheet with a folded corner
    Drawing{"file", lines<95, 25, 40, 25, 40, 135, 120, 135, 120, 50, 95, 25, 95, 50, 120, 50>},
    Drawing{"chevron-down", lines<45, 65, 80, 100, 115, 65>},
    Drawing{"chevron-left", lines<95, 45, 60, 80, 95, 115>},
    Drawing{"chevron-right", lines<65, 45, 100, 80, 65, 115>},
    Drawing{"arrow-up", lines<80, 130, 80, 35, -1, 45, 68, 80, 33, 115, 68>},
    Drawing{"arrow-down", lines<80, 30, 80, 125, -1, 45, 92, 80, 127, 115, 92>},
};

QPainterPath path_of(const QString& name) {
    QPainterPath path;
    const auto* const drawing = std::ranges::find_if(
        drawings, [&](const Drawing& entry) { return name == QLatin1StringView(entry.name); });
    if (drawing == drawings.end()) {
        return path;
    }
    bool starts = true;
    for (std::size_t i = 0; i < drawing->points.size();) {
        if (drawing->points[i] < 0) {
            starts = true;
            ++i;
            continue;
        }
        const QPointF point(drawing->points[i], drawing->points[i + 1]);
        if (starts) {
            path.moveTo(point);
        } else {
            path.lineTo(point);
        }
        starts = false;
        i += 2;
    }
    return path;
}

} // namespace

Icon::Icon(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    setImplicitSize(16, 16);
    connect(this, &Icon::changed, this, &Icon::redraw);
}

void Icon::redraw() {
    stale_ = true;
    update();
}

void Icon::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    redraw();
}

void Icon::itemChange(ItemChange change, const ItemChangeData& data) {
    if (change == ItemDevicePixelRatioHasChanged) {
        redraw();
    }
    QQuickItem::itemChange(change, data);
}

QSGNode* Icon::updatePaintNode(QSGNode* old, UpdatePaintNodeData* /*data*/) {
    auto* node = static_cast<QSGImageNode*>(old);
    if (width() <= 0 || height() <= 0) {
        delete node;
        return nullptr;
    }
    if (node != nullptr && !std::exchange(stale_, false)) {
        return node;
    }
    stale_ = false;
    const double ratio = window()->effectiveDevicePixelRatio();
    QImage image((size() * ratio).toSize(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    const double scale = std::min(image.width(), image.height()) / 16.0;
    painter.scale(scale, scale);
    painter.setPen(QPen(color_, thickness_, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPath(path_of(name_));
    painter.end();

    if (node == nullptr) {
        node = window()->createImageNode();
        node->setOwnsTexture(true);
    }
    node->setTexture(window()->createTextureFromImage(image, QQuickWindow::TextureHasAlphaChannel));
    node->setRect(boundingRect());
    return node;
}

} // namespace ord
