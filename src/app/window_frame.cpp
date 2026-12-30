// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "window_frame.h"

#include <QCursor>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QRegion>
#include <QtWaylandClient/private/qwaylandwindow_p.h>
#include <qguiapplication_platform.h>
#include <qpa/qplatformwindow_p.h>

#include <xdg-shell-client-protocol.h>

#include <algorithm>
#include <array>

namespace ord {
namespace {

constexpr int shadow_margin = 32;
constexpr int resize_margin = 10; // part of the shadow that reacts to the pointer
constexpr int radius = 14;        // of the visible part, as in Main.qml
constexpr int corner = 18;        // distance from a corner that resizes both edges

} // namespace

WindowFrame::WindowFrame(QQuickItem* parent) : QQuickItem(parent) {
    if (floating_) {
        setAcceptHoverEvents(true);
        setAcceptedMouseButtons(Qt::LeftButton);
    }
}

bool WindowFrame::desktopFloats() {
    const QByteArray forced = qgetenv("ORD_FRAME");
    if (!forced.isEmpty()) {
        return forced != "tiling";
    }
    static constexpr std::array tiling{"hyprland", "sway", "niri", "river", "i3", "dwl"};
    const QByteArray desktop = qgetenv("XDG_CURRENT_DESKTOP").toLower();
    return std::ranges::none_of(tiling, [&](const char* name) { return desktop.contains(name); });
}

int WindowFrame::margin() const {
    return shadowed_ ? shadow_margin : 0;
}

void WindowFrame::componentComplete() {
    QQuickItem::componentComplete();
    if (!floating_ || window() == nullptr) {
        return;
    }
    connect(window(), &QWindow::windowStateChanged, this, &WindowFrame::windowStateChanged);
    window()->create();
    windowStateChanged();
}

void WindowFrame::windowStateChanged() {
    const Qt::WindowStates states = window()->windowStates();
    const bool shadowed =
        !states.testAnyFlags(Qt::WindowMaximized | Qt::WindowFullScreen) &&
        window()->nativeInterface<QNativeInterface::Private::QWaylandWindow>() != nullptr;
    if (shadowed != shadowed_) {
        shadowed_ = shadowed;
        applyMargins();
        Q_EMIT shadowedChanged();
    }
}

void WindowFrame::applyMargins() {
    // Private Qt API: Qt has no public one for the window geometry of a shadow.
    if (auto* native = window()->nativeInterface<QNativeInterface::Private::QWaylandWindow>()) {
        const int size = margin();
        native->setCustomMargins({size, size, size, size});
    }
    geometryChange(boundingRect(), {});
}

void WindowFrame::updateTiled() {
    // Private Qt API too. Qt has no signal for it, but snapping always changes the size.
    const auto* native = dynamic_cast<QtWaylandClient::QWaylandWindow*>(window()->handle());
    const bool tiled = native != nullptr && native->toplevelWindowTilingStates() != 0;
    if (tiled != tiled_) {
        tiled_ = tiled;
        Q_EMIT tiledChanged();
    }
}

void WindowFrame::setWantsGlass(bool wants) {
    if (wants == wants_glass_) {
        return;
    }
    wants_glass_ = wants;
    if (wants && blur_ == nullptr && window() != nullptr) {
        blur_ = new WindowBlur(window(), this);
        connect(blur_, &WindowBlur::possibleChanged, this, &WindowFrame::glassChanged);
    }
    updateGlass();
    Q_EMIT glassChanged();
}

void WindowFrame::updateGlass() {
    if (blur_ == nullptr || window() == nullptr) {
        return;
    }
    const int size = margin();
    QRect area = QRect(QPoint(), window()->size()).adjusted(size, size, -size, -size);
    // The protocol wants the coordinates of the surface, but KWin (seen in 6.8.4) counts from the
    // window geometry, so it would add the margin again.
    static const bool kwin = qgetenv("XDG_CURRENT_DESKTOP").toLower().contains("kde");
    if (kwin) {
        area.moveTopLeft({});
    }
    blur_->setRegion(wants_glass_ ? WindowBlur::rounded(area, shadowed_ && !tiled_ ? radius : 0)
                                  : QRegion());
}

void WindowFrame::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    if (!floating_ || window() == nullptr) {
        updateGlass();
        return;
    }
    updateTiled();
    updateGlass();
    // Clicks on the outer part of the shadow go to the window below.
    const int inset = margin() - (shadowed_ ? resize_margin : 0);
    const QRect whole(QPoint(), window()->size());
    window()->setMask(shadowed_ ? QRegion(whole.adjusted(inset, inset, -inset, -inset))
                                : QRegion());
}

Qt::Edges WindowFrame::edgesAt(QPointF point) const {
    if (!shadowed_) {
        return {};
    }
    const QRectF content = boundingRect().adjusted(margin(), margin(), -margin(), -margin());
    if (content.contains(point)) {
        return {};
    }
    const QRectF inner = content.adjusted(corner, corner, -corner, -corner);
    Qt::Edges edges;
    edges.setFlag(Qt::LeftEdge, point.x() < content.left());
    edges.setFlag(Qt::RightEdge, point.x() > content.right());
    edges.setFlag(Qt::TopEdge, point.y() < content.top());
    edges.setFlag(Qt::BottomEdge, point.y() > content.bottom());
    if ((edges & (Qt::LeftEdge | Qt::RightEdge)) != 0) {
        edges.setFlag(Qt::TopEdge, point.y() < inner.top());
        edges.setFlag(Qt::BottomEdge, point.y() > inner.bottom());
    } else {
        edges.setFlag(Qt::LeftEdge, point.x() < inner.left());
        edges.setFlag(Qt::RightEdge, point.x() > inner.right());
    }
    return edges;
}

void WindowFrame::hoverMoveEvent(QHoverEvent* event) {
    const Qt::Edges edges = edgesAt(event->position());
    if (edges == (Qt::LeftEdge | Qt::TopEdge) || edges == (Qt::RightEdge | Qt::BottomEdge)) {
        setCursor(Qt::SizeFDiagCursor);
    } else if (edges == (Qt::RightEdge | Qt::TopEdge) || edges == (Qt::LeftEdge | Qt::BottomEdge)) {
        setCursor(Qt::SizeBDiagCursor);
    } else if (edges == Qt::LeftEdge || edges == Qt::RightEdge) {
        setCursor(Qt::SizeHorCursor);
    } else if (edges == Qt::TopEdge || edges == Qt::BottomEdge) {
        setCursor(Qt::SizeVerCursor);
    } else {
        unsetCursor();
    }
}

void WindowFrame::mousePressEvent(QMouseEvent* event) {
    const Qt::Edges edges = edgesAt(event->position());
    if (!edges || !window()->startSystemResize(edges)) {
        event->ignore();
    }
}

void WindowFrame::showWindowMenu(QPointF position) {
    // Qt can only do this from a decoration plugin.
    auto* native = window()->nativeInterface<QNativeInterface::Private::QWaylandWindow>();
    auto* application = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (native == nullptr || application == nullptr) {
        return;
    }
    auto* toplevel = native->surfaceRole<xdg_toplevel>();
    if (toplevel != nullptr && application->lastInputSeat() != nullptr) {
        // The request takes a position relative to the window geometry.
        const QPoint point = position.toPoint() - QPoint(margin(), margin());
        xdg_toplevel_show_window_menu(toplevel, application->lastInputSeat(),
                                      application->lastInputSerial(), point.x(), point.y());
    }
}

} // namespace ord
