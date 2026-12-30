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
    bool filled = false;
};

template <int... Tenths>
constexpr std::array<double, sizeof...(Tenths)> lines{
    (Tenths < 0 ? next : static_cast<double>(Tenths) / 10)...};

constexpr std::array drawings{
    Drawing{"plus", lines<80, 30, 80, 130, -1, 30, 80, 130, 80>},
    Drawing{"close", lines<45, 45, 115, 115, -1, 115, 45, 45, 115>},
    // Two sheets
    Drawing{"copy", lines<60, 60, 130, 60, 130, 130, 60, 130, 60, 60, -1, 100, 42, 100, 30, 30, 30,
                          30, 100, 42, 100>},
    Drawing{"check", lines<30, 85, 65, 120, 130, 45>},
    // An arrow into a tray
    Drawing{"save", lines<80, 25, 80, 95, -1, 50, 67, 80, 97, 110, 67, -1, 30, 100, 30, 130, 130,
                          130, 130, 100>},
    // A padlock
    Drawing{"lock", lines<35, 70, 125, 70, 125, 135, 35, 135, 35, 70, -1, 52, 70, 52, 48, 58, 33,
                          70, 25, 80, 23, 90, 25, 102, 33, 108, 48, 108, 70, -1, 80, 96, 80, 110>},
    // A globe
    Drawing{"network", lines<80, 25, 41, 41, 25, 80, 41, 119, 80, 135, 119, 119, 135, 80, 119, 41,
                             80, 25, -1, 25, 80, 135, 80, -1, 80, 25, 62, 45, 55, 80, 62, 115, 80,
                             135, 98, 115, 105, 80, 98, 45, 80, 25>},
    // A ring with a bit
    Drawing{"key", lines<55, 75, 38, 82, 30, 100, 38, 118, 55, 125, 72, 118, 80, 100, 72, 82, 55,
                         75, -1, 73, 82, 125, 30, -1, 108, 48, 124, 64, -1, 92, 64, 104, 76>},
    // An arrow that goes round
    Drawing{"refresh", lines<122, 55, 108, 38, 80, 30, 45, 45, 30, 80, 45, 115, 80, 130, 112, 118,
                             128, 90, -1, 125, 28, 125, 58, 95, 58>},
    Drawing{"play", lines<52, 32, 124, 80, 52, 128, 52, 32>, true},
    Drawing{"pause", lines<56, 35, 56, 125, -1, 104, 35, 104, 125>},
    // A loudspeaker
    Drawing{"sound", lines<25, 62, 48, 62, 78, 36, 78, 124, 48, 98, 25, 98, 25, 62, -1, 97, 58, 106,
                           68, 106, 92, 97, 102, -1, 113, 42, 129, 62, 129, 98, 113, 118>},
    Drawing{"sound-off", lines<25, 62, 48, 62, 78, 36, 78, 124, 48, 98, 25, 98, 25, 62, -1, 100, 64,
                               132, 96, -1, 132, 64, 100, 96>},
    Drawing{"spinner", lines<80, 30, 99, 34, 115, 45, 126, 61, 130, 80, 126, 99, 115, 115, 99, 126,
                             80, 130, 61, 126, 45, 115, 34, 99, 30, 80>},
    // A sheet with a folded corner
    Drawing{"file", lines<95, 25, 40, 25, 40, 135, 120, 135, 120, 50, 95, 25, 95, 50, 120, 50>},
    Drawing{"columns", lines<25, 32, 135, 32, 135, 128, 25, 128, 25, 32, -1, 80, 32, 80, 128>},
    Drawing{"chevron-down", lines<45, 65, 80, 100, 115, 65>},
    Drawing{"chevron-left", lines<95, 45, 60, 80, 95, 115>},
    Drawing{"chevron-right", lines<65, 45, 100, 80, 65, 115>},
    Drawing{"folder",
            lines<20, 45, 28, 35, 62, 35, 76, 50, 132, 50, 140, 58, 140, 120, 132, 128, 28, 128, 20,
                  120, 20, 45>,
            true},
    Drawing{"code",
            lines<52, 45, 20, 80, 52, 115, -1, 108, 45, 140, 80, 108, 115, -1, 92, 35, 68, 125>},
    Drawing{"braces", lines<62, 28, 50, 31, 45, 40, 45, 64, 40, 74, 28, 80, 40, 86, 45, 96, 45, 120,
                            50, 129, 62, 132, -1, 98, 28, 110, 31, 115, 40, 115, 64, 120, 74, 132,
                            80, 120, 86, 115, 96, 115, 120, 110, 129, 98, 132>},
    Drawing{
        "gear",
        lines<80, 22, 80, 40, -1, 80, 120, 80, 138, -1, 22, 80, 40, 80, -1, 120, 80, 138, 80, -1,
              39, 39, 52, 52, -1, 108, 108, 121, 121, -1, 121, 39, 108, 52, -1, 52, 108, 39, 121,
              -1, 80, 44, 105, 55, 116, 80, 105, 105, 80, 116, 55, 105, 44, 80, 55, 55, 80, 44>},
    Drawing{"terminal", lines<22, 30, 138, 30, 138, 130, 22, 130, 22, 30, -1, 45, 58, 67, 80, 45,
                              102, -1, 80, 103, 110, 103>},
    Drawing{"table", lines<22, 30, 138, 30, 138, 130, 22, 130, 22, 30, -1, 22, 63, 138, 63, -1, 22,
                           97, 138, 97, -1, 65, 30, 65, 130>},
    Drawing{"database", lines<32, 42, 50, 30, 80, 26, 110, 30, 128, 42, 110, 54, 80, 58, 50, 54, 32,
                              42, 32, 118, 50, 130, 80, 134, 110, 130, 128, 118, 128, 42, -1, 32,
                              80, 50, 92, 80, 96, 110, 92, 128, 80>},
    Drawing{"document", lines<95, 22, 38, 22, 38, 138, 122, 138, 122, 48, 95, 22, -1, 57, 65, 103,
                              65, -1, 57, 88, 103, 88, -1, 57, 111, 85, 111>},
    Drawing{"search", lines<70, 28, 100, 40, 112, 70, 100, 100, 70, 112, 40, 100, 28, 70, 40, 40,
                            70, 28, -1, 101, 101, 134, 134>},
    Drawing{"new-file", lines<95, 22, 38, 22, 38, 138, 122, 138, 122, 48, 95, 22, -1, 80, 65, 80,
                              111, -1, 57, 88, 103, 88>},
    // Two lines of commits that part
    Drawing{"branch",
            lines<48, 60, 48, 100, -1, 48, 28, 36, 32, 32, 44, 36, 56, 48, 60, 60, 56, 64, 44, 60,
                  32, 48, 28, -1, 48, 100, 36, 104, 32, 116, 36, 128, 48, 132, 60, 128, 64, 116, 60,
                  104, 48, 100, -1, 112, 28, 100, 32, 96, 44, 100, 56, 112, 60, 124, 56, 128, 44,
                  124, 32, 112, 28, -1, 112, 60, 108, 78, 94, 86, 66, 88, 48, 98>},
    // The head and the shoulders of a person
    Drawing{"person",
            lines<80, 25, 63, 32, 56, 49, 63, 66, 80, 73, 97, 66, 104, 49, 97, 32, 80, 25, -1, 30,
                  133, 34, 110, 50, 96, 80, 91, 110, 96, 126, 110, 130, 133, 30, 133>},
    // Two panels next to each other
    Drawing{"split", lines<22, 34, 138, 34, 138, 126, 22, 126, 22, 34, -1, 80, 34, 80, 126>},
    // Lines that get shorter
    // A pencil
    Drawing{"pen",
            lines<28, 132, 36, 100, 106, 30, 130, 54, 60, 124, 28, 132, -1, 90, 46, 114, 70>},
    // A marker above a line
    Drawing{"highlight", lines<56, 84, 102, 28, 128, 52, 74, 102, 56, 84, 44, 106, 54, 114, 74, 102,
                               -1, 28, 134, 132, 134>},
    Drawing{
        "underline",
        lines<50, 28, 50, 76, 58, 94, 80, 102, 102, 94, 110, 76, 110, 28, -1, 40, 130, 120, 130>},
    Drawing{"strikethrough", lines<108, 48, 98, 34, 80, 28, 62, 34, 52, 48, 58, 66, -1, 28, 80, 132,
                                   80, -1, 102, 94, 108, 110, 98, 126, 80, 132, 62, 126, 52, 112>},
    // A sheet with a folded corner and lines
    Drawing{"note", lines<30, 28, 96, 28, 130, 62, 130, 132, 30, 132, 30, 28, -1, 96, 28, 96, 62,
                          130, 62, -1, 54, 86, 106, 86, -1, 54, 108, 90, 108>},
    Drawing{"text-box", lines<24, 24, 136, 24, 136, 136, 24, 136, 24, 24, -1, 54, 56, 106, 56, -1,
                              80, 56, 80, 108>},
    Drawing{"trash", lines<30, 46, 130, 46, -1, 62, 46, 62, 28, 98, 28, 98, 46, -1, 42, 46, 50, 134,
                           110, 134, 118, 46, -1, 68, 68, 68, 112, -1, 92, 68, 92, 112>},
    Drawing{"undo", lines<55, 40, 30, 65, 55, 90, -1, 30, 65, 95, 65, 115, 73, 125, 92, 115, 112,
                          95, 120, 60, 120>},
    Drawing{"filter", lines<30, 48, 130, 48, -1, 50, 80, 110, 80, -1, 68, 112, 92, 112>},
    Drawing{"arrow-up", lines<80, 130, 80, 35, -1, 45, 68, 80, 33, 115, 68>},
    Drawing{"arrow-down", lines<80, 30, 80, 125, -1, 45, 92, 80, 127, 115, 92>},
};

const Drawing* find_drawing(const QString& name) {
    const auto* const found = std::ranges::find_if(
        drawings, [&](const Drawing& entry) { return name == QLatin1StringView(entry.name); });
    return found != drawings.end() ? found : nullptr;
}

QPainterPath path_of(const Drawing* drawing) {
    QPainterPath path;
    if (drawing == nullptr) {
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
    const Drawing* drawing = find_drawing(name_);
    if (drawing != nullptr && drawing->filled) {
        painter.setBrush(color_);
    }
    painter.drawPath(path_of(drawing));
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
