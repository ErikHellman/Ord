// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "window_blur.h"

#include <QGuiApplication>
#include <QPlatformSurfaceEvent>
#include <QWindow>
#include <qguiapplication_platform.h>
#include <qpa/qplatformwindow_p.h>

#include <ext-background-effect-v1-client-protocol.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace ord {

WindowBlur::WindowBlur(QWindow* window, QObject* parent) : QObject(parent), window_(window) {
    auto* application = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (application == nullptr || window == nullptr) {
        return;
    }
    window->installEventFilter(this);
    // Qt handles the events of this queue on this thread, so there is no wait here.
    registry_ = wl_display_get_registry(application->display());
    static constexpr wl_registry_listener listener{
        .global =
            [](void* data, wl_registry* registry, std::uint32_t name, const char* interface,
               std::uint32_t version) {
                auto* self = static_cast<WindowBlur*>(data);
                if (std::strcmp(interface, wl_compositor_interface.name) == 0) {
                    self->compositor_ = static_cast<wl_compositor*>(
                        wl_registry_bind(registry, name, &wl_compositor_interface, 1));
                } else if (std::strcmp(interface,
                                       ext_background_effect_manager_v1_interface.name) == 0) {
                    static constexpr ext_background_effect_manager_v1_listener capabilities{
                        .capabilities = [](void* owner, ext_background_effect_manager_v1* /*from*/,
                                           std::uint32_t flags) {
                            auto* blur = static_cast<WindowBlur*>(owner);
                            const bool possible =
                                (flags & EXT_BACKGROUND_EFFECT_MANAGER_V1_CAPABILITY_BLUR) != 0;
                            if (possible != blur->possible_) {
                                blur->possible_ = possible;
                                blur->apply();
                                Q_EMIT blur->possibleChanged();
                            }
                        }};
                    self->manager_ =
                        static_cast<ext_background_effect_manager_v1*>(wl_registry_bind(
                            registry, name, &ext_background_effect_manager_v1_interface,
                            std::min(version, 1U)));
                    ext_background_effect_manager_v1_add_listener(self->manager_, &capabilities,
                                                                  self);
                }
            },
        .global_remove = [](void*, wl_registry*, std::uint32_t) {}};
    wl_registry_add_listener(registry_, &listener, this);
}

WindowBlur::~WindowBlur() {
    surfaceGone();
    if (manager_ != nullptr) {
        ext_background_effect_manager_v1_destroy(manager_);
    }
    if (compositor_ != nullptr) {
        wl_compositor_destroy(compositor_);
    }
    if (registry_ != nullptr) {
        wl_registry_destroy(registry_);
    }
}

void WindowBlur::surfaceGone() {
    if (effect_ != nullptr) {
        ext_background_effect_surface_v1_destroy(effect_);
        effect_ = nullptr;
    }
}

// A window that hides loses its surface, and gets a new one when it shows again.
bool WindowBlur::eventFilter(QObject* object, QEvent* event) {
    if (event->type() == QEvent::PlatformSurface &&
        static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() ==
            QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
        surfaceGone();
    } else if (event->type() == QEvent::Expose) {
        if (window_->isExposed()) {
            if (effect_ == nullptr) {
                apply();
            }
        } else {
            surfaceGone();
        }
    }
    return QObject::eventFilter(object, event);
}

void WindowBlur::setRegion(const QRegion& region) {
    if (region != region_) {
        region_ = region;
        apply();
    }
}

void WindowBlur::apply() {
    if (manager_ == nullptr || compositor_ == nullptr || window_ == nullptr || !possible_) {
        return;
    }
    if (effect_ == nullptr) {
        auto* native = window_->nativeInterface<QNativeInterface::Private::QWaylandWindow>();
        if (region_.isEmpty() || native == nullptr || native->surface() == nullptr) {
            return;
        }
        effect_ =
            ext_background_effect_manager_v1_get_background_effect(manager_, native->surface());
    }
    wl_region* region = nullptr;
    if (!region_.isEmpty()) {
        region = wl_compositor_create_region(compositor_);
        for (const QRect& each : region_) {
            wl_region_add(region, each.x(), each.y(), each.width(), each.height());
        }
    }
    ext_background_effect_surface_v1_set_blur_region(effect_, region);
    if (region != nullptr) {
        wl_region_destroy(region);
    }
    window_->requestUpdate(); // it comes with the next frame
}

QRegion WindowBlur::rounded(const QRect& area, int radius) {
    if (radius <= 0) {
        return area;
    }
    QRegion region(area.adjusted(0, radius, 0, -radius));
    for (int row = 0; row < radius; ++row) {
        const double up = radius - row - 0.5;
        const int in =
            static_cast<int>(std::ceil(radius - std::sqrt((radius * radius) - (up * up))));
        const int width = area.width() - (2 * in);
        region += QRect(area.x() + in, area.y() + row, width, 1);
        region += QRect(area.x() + in, area.y() + area.height() - 1 - row, width, 1);
    }
    return region;
}

} // namespace ord
