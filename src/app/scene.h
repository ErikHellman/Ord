// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QQuickWindow>
#include <QSGNode>
#include <QTextLayout>

namespace ord::scene {

// Small helpers for the views that make their own scene graph nodes.
void place(QSGTransformNode* node, double x, double y);
void remove_children(QSGNode* node);
void add_rectangle(QQuickWindow* window, QSGNode* parent, const QRectF& rect, const QColor& color);
QSGTransformNode* text_node(QQuickWindow* window, QTextLayout* layout, const QColor& color);

} // namespace ord::scene
