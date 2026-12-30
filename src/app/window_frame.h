// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "window_blur.h"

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
    Q_PROPERTY(bool system READ systemTitleBar CONSTANT FINAL)
    Q_PROPERTY(bool shadowed READ isShadowed NOTIFY shadowedChanged FINAL)
    Q_PROPERTY(bool tiled READ isTiled NOTIFY tiledChanged FINAL)
    // The window may be translucent, because the desktop blurs what is behind it.
    Q_PROPERTY(bool glass READ isGlass NOTIFY glassChanged FINAL)
    Q_PROPERTY(bool wantsGlass MEMBER wants_glass_ WRITE setWantsGlass NOTIFY glassChanged FINAL)
    Q_PROPERTY(int margin READ margin NOTIFY shadowedChanged FINAL)

public:
    explicit WindowFrame(QQuickItem* parent = nullptr);

    bool isFloating() const { return floating_; }
    bool isShadowed() const { return shadowed_; }
    // Snapped to an edge of the screen. The margin stays, so that the free edges still resize.
    bool isTiled() const { return tiled_; }
    int margin() const;
    bool isGlass() const { return wants_glass_ && blur_ != nullptr && blur_->isPossible(); }
    void setWantsGlass(bool wants);

    // `position` is in window coordinates.
    Q_INVOKABLE void showWindowMenu(QPointF position);

    // Whether windows float on this desktop. ORD_FRAME=floating|tiling overrides it.
    static bool desktopFloats();
    // Windows that open later get the title bar of the desktop, and no buttons of ours.
    static void setSystemTitleBar(bool on) { system_title_bar_ = on; }
    static bool systemTitleBar() { return system_title_bar_; }

Q_SIGNALS:
    void shadowedChanged();
    void tiledChanged();
    void glassChanged();

protected:
    void componentComplete() override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    void windowStateChanged();
    void applyMargins();
    void updateTiled();
    void updateGlass();
    Qt::Edges edgesAt(QPointF point) const;

    static inline bool system_title_bar_ = false;
    bool floating_ = desktopFloats() && !system_title_bar_;
    bool shadowed_ = false;
    bool tiled_ = false;
    bool wants_glass_ = false;
    WindowBlur* blur_ = nullptr;
};

} // namespace ord
