// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QQuickItem>
#include <qqmlregistration.h>

namespace ord {

// The frame that we draw around our own window content.
//
// Where windows float, the window has a transparent margin for the shadow. The
// compositor gets the window geometry without that margin, so it places, snaps and
// tiles the visible part. The outer edge of the visible part can be dragged to
// resize. On tiling compositors there is no margin and no button.
class WindowFrame : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool floating READ isFloating CONSTANT FINAL)
    Q_PROPERTY(bool shadowed READ isShadowed NOTIFY shadowedChanged FINAL)
    Q_PROPERTY(int margin READ margin NOTIFY shadowedChanged FINAL)

public:
    explicit WindowFrame(QQuickItem* parent = nullptr);

    bool isFloating() const { return floating_; }
    bool isShadowed() const { return shadowed_; }
    int margin() const;

    // `position` is in window coordinates.
    Q_INVOKABLE void showWindowMenu(QPointF position);

    // Whether windows float on this desktop. ORD_FRAME=floating|tiling overrides it.
    static bool desktopFloats();

Q_SIGNALS:
    void shadowedChanged();

protected:
    void componentComplete() override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    void windowStateChanged();
    void applyMargins();
    Qt::Edges edgesAt(QPointF point) const;

    bool floating_ = desktopFloats();
    bool shadowed_ = floating_;
};

} // namespace ord
