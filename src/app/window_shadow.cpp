// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "window_shadow.h"

#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

namespace ord {
namespace {

constexpr double radius = 14; // of the corners of the window
constexpr double sigma = 11;
constexpr double down = 6; // the light comes from above
constexpr double darkest = 0.35;
constexpr int rings = 14;
constexpr double reach = 31; // The margin of the window has 32.

struct Edge {
    QPointF at;
    QPointF out; // its direction, with length 1
};

// Points along the edge of the window, close together where the shadow changes
std::vector<Edge> edge_of(QSizeF window) {
    std::vector<Edge> all;
    const double w = window.width();
    const double h = window.height();
    const std::array centers{QPointF(w - radius, radius), QPointF(w - radius, h - radius),
                             QPointF(radius, h - radius), QPointF(radius, radius)};
    const std::array sides{QPointF(0, 1), QPointF(-1, 0), QPointF(0, -1), QPointF(1, 0)};
    constexpr int arc = 8;
    for (std::size_t corner = 0; corner < centers.size(); ++corner) {
        for (int i = 0; i <= arc; ++i) {
            const double angle =
                (static_cast<double>(corner) - 1 + (static_cast<double>(i) / arc)) *
                std::numbers::pi / 2;
            const QPointF out(std::cos(angle), std::sin(angle));
            all.push_back({.at = centers[corner] + (out * radius), .out = out});
        }
        const Edge from = all.back();
        const double length = (corner % 2 == 0 ? h : w) - (2 * radius);
        for (const double step : {4.0, 9.0, 15.0, 22.0, 32.0}) {
            if (step < length / 2) {
                all.push_back({.at = from.at + (sides[corner] * step), .out = from.out});
            }
        }
        for (const double step : {32.0, 22.0, 15.0, 9.0, 4.0}) {
            if (step < length / 2) {
                all.push_back({.at = from.at + (sides[corner] * (length - step)), .out = from.out});
            }
        }
    }
    all.push_back(all.front());
    return all;
}

} // namespace

WindowShadow::WindowShadow(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
}

double WindowShadow::strengthAt(QPointF point, QSizeF window) {
    const auto along = [](double at, double size) {
        constexpr double scale = sigma * std::numbers::sqrt2;
        return (std::erf(at / scale) - std::erf((at - size) / scale)) / 2;
    };
    return along(point.x(), window.width()) * along(point.y() - down, window.height());
}

QSGNode* WindowShadow::updatePaintNode(QSGNode* old, UpdatePaintNodeData* /*data*/) {
    auto* node = static_cast<QSGGeometryNode*>(old);
    if (width() < 2 * radius || height() < 2 * radius) {
        delete node;
        return nullptr;
    }
    const std::vector<Edge> edge = edge_of(size());
    const int count = static_cast<int>(edge.size());
    const int vertices = count * (rings + 1);
    const int indices = (count - 1) * rings * 6;
    if (node == nullptr) {
        node = new QSGGeometryNode;
        node->setMaterial(new QSGVertexColorMaterial);
        node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial);
        auto* geometry = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), vertices,
                                         indices, QSGGeometry::UnsignedShortType);
        geometry->setDrawingMode(QSGGeometry::DrawTriangles);
        node->setGeometry(geometry);
    } else {
        node->geometry()->allocate(vertices, indices);
    }
    QSGGeometry::ColoredPoint2D* vertex = node->geometry()->vertexDataAsColoredPoint2D();
    for (int ring = 0; ring <= rings; ++ring) {
        // It begins below the smooth edge of the window.
        const double away = (static_cast<double>(ring) / rings * (reach + 0.5)) - 0.5;
        for (const Edge& each : edge) {
            const QPointF at = each.at + (each.out * away);
            const double alpha = ring == rings ? 0 : darkest * strengthAt(at, size());
            vertex->set(static_cast<float>(at.x()), static_cast<float>(at.y()), 0, 0, 0,
                        static_cast<uchar>(std::lround(alpha * 255)));
            ++vertex;
        }
    }
    quint16* index = node->geometry()->indexDataAsUShort();
    for (int ring = 0; ring < rings; ++ring) {
        for (int i = 0; i + 1 < count; ++i) {
            const int a = (ring * count) + i;
            for (const int each : {a, a + 1, a + count, a + 1, a + count + 1, a + count}) {
                *index++ = static_cast<quint16>(each);
            }
        }
    }
    node->markDirty(QSGNode::DirtyGeometry);
    return node;
}

} // namespace ord
