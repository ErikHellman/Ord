// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "scene.h"

#include <QSGRectangleNode>
#include <QSGTextNode>
#include <QSGVertexColorMaterial>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace ord::scene {

void place(QSGTransformNode* node, double x, double y) {
    QMatrix4x4 matrix;
    matrix.translate(static_cast<float>(x), static_cast<float>(y));
    if (node->matrix() != matrix) {
        node->setMatrix(matrix);
    }
}

void remove_children(QSGNode* node) {
    while (QSGNode* child = node->firstChild()) {
        delete child;
    }
}

void add_rectangle(QQuickWindow* window, QSGNode* parent, const QRectF& rect, const QColor& color) {
    QSGRectangleNode* node = window->createRectangleNode();
    node->setRect(rect);
    node->setColor(color);
    parent->appendChildNode(node);
}

namespace {

QSGGeometry::ColoredPoint2D colored(QPointF point, const QColor& color, double opacity) {
    const double alpha = color.alphaF() * opacity;
    const auto part = [alpha](float value) {
        return static_cast<uchar>(std::lround(value * alpha * 255));
    };
    QSGGeometry::ColoredPoint2D result{};
    result.set(static_cast<float>(point.x()), static_cast<float>(point.y()), part(color.redF()),
               part(color.greenF()), part(color.blueF()),
               static_cast<uchar>(std::lround(alpha * 255)));
    return result;
}

void add_triangles(QSGNode* parent, std::span<const QSGGeometry::ColoredPoint2D> points) {
    if (points.empty()) {
        return;
    }
    auto* node = new QSGGeometryNode;
    auto* geometry = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(),
                                     static_cast<int>(points.size()));
    geometry->setDrawingMode(QSGGeometry::DrawTriangles);
    std::ranges::copy(points, geometry->vertexDataAsColoredPoint2D());
    node->setGeometry(geometry);
    node->setFlag(QSGNode::OwnsGeometry);
    auto* material = new QSGVertexColorMaterial;
    material->setFlag(QSGMaterial::Blending);
    node->setMaterial(material);
    node->setFlag(QSGNode::OwnsMaterial);
    parent->appendChildNode(node);
}

QPointF normal(QPointF from, QPointF to) {
    const QPointF way = to - from;
    const double length = std::hypot(way.x(), way.y());
    return length > 0 ? QPointF(way.y(), -way.x()) / length : QPointF();
}

// For each point the way out of the corner, so that both edges move by 1
std::vector<QPointF> corners(std::span<const QPointF> points, bool closed) {
    std::vector<QPointF> result;
    const std::size_t count = points.size();
    for (std::size_t i = 0; i < count; ++i) {
        const bool first = i == 0 && !closed;
        const bool last = i + 1 == count && !closed;
        const QPointF after = last ? QPointF() : normal(points[i], points[(i + 1) % count]);
        const QPointF before =
            first ? QPointF() : normal(points[(i + count - 1) % count], points[i]);
        const QPointF sum = before + after;
        const double square = QPointF::dotProduct(sum, sum);
        // A sharp corner does not get longer than three times the width.
        result.push_back(first || last ? sum : sum * std::min(3.0, 2 / std::max(square, 0.01)));
    }
    return result;
}

} // namespace

std::vector<QPointF> rounded(const QRectF& rect, double radius) {
    radius = std::min({radius, rect.width() / 2, rect.height() / 2});
    if (radius <= 0) {
        return {rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft()};
    }
    const int steps = std::clamp(static_cast<int>(radius), 4, 16);
    const std::array centers{QPointF(rect.right() - radius, rect.top() + radius),
                             QPointF(rect.right() - radius, rect.bottom() - radius),
                             QPointF(rect.left() + radius, rect.bottom() - radius),
                             QPointF(rect.left() + radius, rect.top() + radius)};
    std::vector<QPointF> points;
    for (int corner = 0; corner < 4; ++corner) {
        for (int i = 0; i <= steps; ++i) {
            const double angle =
                (corner - 1 + (static_cast<double>(i) / steps)) * std::numbers::pi / 2;
            points.push_back(centers.at(static_cast<std::size_t>(corner)) +
                             (QPointF(std::cos(angle), std::sin(angle)) * radius));
        }
    }
    return points;
}

void add_polygon(QSGNode* parent, std::span<const QPointF> convex, const QColor& color,
                 double ratio) {
    if (convex.size() < 3 || color.alpha() == 0) {
        return;
    }
    double area = 0;
    for (std::size_t i = 0; i < convex.size(); ++i) {
        const QPointF a = convex[i];
        const QPointF b = convex[(i + 1) % convex.size()];
        area += (a.x() * b.y()) - (b.x() * a.y());
    }
    const double soft = (area < 0 ? -0.5 : 0.5) / ratio;
    const std::vector<QPointF> out = corners(convex, true);
    std::vector<QSGGeometry::ColoredPoint2D> points;
    points.reserve(convex.size() * 9);
    const auto inner = [&](std::size_t i) { return convex[i] - (out[i] * soft); };
    const auto outer = [&](std::size_t i) { return convex[i] + (out[i] * soft); };
    for (std::size_t i = 0; i < convex.size(); ++i) {
        const std::size_t next = (i + 1) % convex.size();
        if (i > 0 && next > 0) {
            points.push_back(colored(inner(0), color, 1));
            points.push_back(colored(inner(i), color, 1));
            points.push_back(colored(inner(next), color, 1));
        }
        points.push_back(colored(inner(i), color, 1));
        points.push_back(colored(outer(i), color, 0));
        points.push_back(colored(outer(next), color, 0));
        points.push_back(colored(inner(i), color, 1));
        points.push_back(colored(outer(next), color, 0));
        points.push_back(colored(inner(next), color, 1));
    }
    add_triangles(parent, points);
}

void add_line(QSGNode* parent, std::span<const QPointF> points, double width, const QColor& color,
              double ratio, bool closed) {
    if (points.size() < 2 || width <= 0) {
        return;
    }
    const std::vector<QPointF> out = corners(points, closed);
    // A line that is thinner than a pixel is paler instead.
    const double opacity = std::min(1.0, width * ratio);
    const double half = std::max(width, 1 / ratio) / 2;
    const double soft = 0.5 / ratio;
    const std::array offsets{-half - soft, -half + soft, half - soft, half + soft};
    std::vector<QSGGeometry::ColoredPoint2D> all;
    for (std::size_t i = 0; i + (closed ? 0 : 1) < points.size(); ++i) {
        const std::size_t next = (i + 1) % points.size();
        for (std::size_t band = 0; band < 3; ++band) {
            const double from = band == 0 ? 0 : opacity;
            const double to = band == 2 ? 0 : opacity;
            const auto a = colored(points[i] + (out[i] * offsets.at(band)), color, from);
            const auto b = colored(points[i] + (out[i] * offsets.at(band + 1)), color, to);
            const auto c = colored(points[next] + (out[next] * offsets.at(band)), color, from);
            const auto d = colored(points[next] + (out[next] * offsets.at(band + 1)), color, to);
            for (const auto& point : {a, b, c, b, d, c}) {
                all.push_back(point);
            }
        }
    }
    add_triangles(parent, all);
}

QSGTransformNode* text_node(QQuickWindow* window, QTextLayout* layout, const QColor& color) {
    auto* transform = new QSGTransformNode;
    QSGTextNode* text = window->createTextNode();
    text->setColor(color);
    text->setRenderType(static_cast<QSGTextNode::RenderType>(QQuickWindow::textRenderType()));
    text->addTextLayout({}, layout);
    transform->appendChildNode(text);
    return transform;
}

} // namespace ord::scene
