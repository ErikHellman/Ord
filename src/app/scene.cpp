// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "scene.h"

#include <QSGRectangleNode>
#include <QSGTextNode>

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
