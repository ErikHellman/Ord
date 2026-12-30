// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QQuickItem>
#include <qqmlregistration.h>

namespace ord {

// The shadow around a window with round corners. The item is as large as the window, and the
// shadow is outside of it. It leaves the window itself free, because that can be translucent.
class WindowShadow : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT

public:
    explicit WindowShadow(QQuickItem* parent = nullptr);

    // From 0 to 1, at a point in the coordinates of the window
    static double strengthAt(QPointF point, QSizeF window);

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;
};

} // namespace ord
