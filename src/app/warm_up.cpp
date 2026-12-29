// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "warm_up.h"

#include "startup_trace.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <fontconfig/fontconfig.h>

#include <cstdlib>
#include <string_view>

namespace ord {
namespace {

// Loads the EGL driver, which for Mesa includes LLVM. The display is not the one that
// Qt uses, and stays alive so that the driver is not unloaded.
void load_graphics_driver() {
    const char* extensions = eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS);
    if (extensions == nullptr ||
        !std::string_view(extensions).contains("EGL_MESA_platform_surfaceless")) {
        return;
    }
    EGLDisplay display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, nullptr, nullptr);
    if (display != EGL_NO_DISPLAY) {
        eglInitialize(display, nullptr, nullptr);
    }
    trace::mark("driver_ready");
}

bool uses_opengl() {
    // Called before other threads exist.
    const auto is = [](const char* name, std::string_view value) {
        const char* set = std::getenv(name); // NOLINT(concurrency-mt-unsafe)
        return set != nullptr && value == set;
    };
    return !is("QT_QUICK_BACKEND", "software") && !is("QSG_RHI_BACKEND", "vulkan");
}

} // namespace

WarmUp::WarmUp()
    : fonts_([] {
          FcInit();
          trace::mark("fonts_ready");
      }) {
    if (uses_opengl()) {
        graphics_ = std::jthread(load_graphics_driver);
    }
}

} // namespace ord
