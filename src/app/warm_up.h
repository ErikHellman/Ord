// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <future>
#include <semaphore>
#include <thread>

namespace ord {

// Does slow, independent parts of the Qt startup early on threads of their own:
// loading the graphics driver and reading the font configuration. Qt finds them done
// when it gets there, or waits for the rest. Also chooses the graphics API.
class WarmUp {
public:
    // Call at the start of main.
    WarmUp();

    // Call when QGuiApplication exists. Loading the graphics driver holds the lock of the
    // dynamic loader for long, and QGuiApplication needs that lock too.
    void applicationCreated();

    // Call before the first window is created. Selects Vulkan if a GPU supports it, and
    // OpenGL if not. The Qt variables QSG_RHI_BACKEND and QT_QUICK_BACKEND take precedence.
    void chooseGraphicsApi();

    // The fonts of the interface are there after this. Call it once.
    void waitForFonts();

private:
    std::binary_semaphore application_created_{0};
    std::binary_semaphore fonts_ready_{0};
    std::future<bool> vulkan_usable_;
    std::jthread fonts_;
    std::jthread opengl_;
};

} // namespace ord
