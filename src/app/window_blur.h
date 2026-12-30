// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QObject>
#include <QPointer>
#include <QRegion>

struct wl_registry;
struct wl_compositor;
struct ext_background_effect_manager_v1;
struct ext_background_effect_surface_v1;
class QWindow;

namespace ord {

// Asks a Wayland compositor to blur what is behind a window. Without a blur, text on a
// translucent window is hard to read, so then the window stays solid.
class WindowBlur : public QObject {
    Q_OBJECT

public:
    explicit WindowBlur(QWindow* window, QObject* parent = nullptr);
    ~WindowBlur() override;
    Q_DISABLE_COPY_MOVE(WindowBlur)

    // The compositor can do it. The answer comes a moment after the start.
    bool isPossible() const { return possible_; }
    // The part of the window with a blur, in its coordinates. Empty for none.
    void setRegion(const QRegion& region);

    // A rectangle with round corners
    static QRegion rounded(const QRect& area, int radius);

Q_SIGNALS:
    void possibleChanged();

private:
    void apply();
    void surfaceGone();
    bool eventFilter(QObject* object, QEvent* event) override;

    QPointer<QWindow> window_;
    wl_registry* registry_ = nullptr;
    wl_compositor* compositor_ = nullptr;
    ext_background_effect_manager_v1* manager_ = nullptr;
    ext_background_effect_surface_v1* effect_ = nullptr;
    QRegion region_;
    bool possible_ = false;
};

} // namespace ord
