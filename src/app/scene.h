// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QQuickWindow>
#include <QSGNode>
#include <QTextLayout>

#include <span>
#include <vector>

namespace ord::scene {

// Small helpers for the views that make their own scene graph nodes.
void place(QSGTransformNode* node, double x, double y);
void remove_children(QSGNode* node);
void add_rectangle(QQuickWindow* window, QSGNode* parent, const QRectF& rect, const QColor& color);
// These have smooth edges. `ratio` is the one of the device.
void add_polygon(QSGNode* parent, std::span<const QPointF> convex, const QColor& color,
                 double ratio);
void add_line(QSGNode* parent, std::span<const QPointF> points, double width, const QColor& color,
              double ratio, bool closed = false);
std::vector<QPointF> rounded(const QRectF& rect, double radius);
QSGTransformNode* text_node(QQuickWindow* window, QTextLayout* layout, const QColor& color);

} // namespace ord::scene
