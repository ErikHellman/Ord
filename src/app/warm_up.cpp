// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "warm_up.h"

#include "startup_trace.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <dlfcn.h>
#include <fontconfig/fontconfig.h>

#include <QByteArray>
#include <QFont>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QQuickWindow>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>
#include <vector>

namespace ord {
namespace {

// The few Vulkan declarations that are needed to find a GPU. Their binary layout is fixed
// by the Vulkan 1.0 specification.
namespace vk {

using Instance = struct InstanceHandle*;
using PhysicalDevice = struct PhysicalDeviceHandle*;

struct InstanceCreateInfo {
    std::int32_t type = 1; // VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO
    const void* next = nullptr;
    std::uint32_t flags = 0;
    const void* application = nullptr;
    std::uint32_t layer_count = 0;
    const char* const* layers = nullptr;
    std::uint32_t extension_count = 0;
    const char* const* extensions = nullptr;
};
static_assert(sizeof(InstanceCreateInfo) == 64);

struct PhysicalDeviceProperties {
    std::uint32_t api_version;
    std::uint32_t driver_version;
    std::uint32_t vendor;
    std::uint32_t device;
    std::int32_t type;
    std::array<std::byte, 1024> rest; // the real structure has 824 bytes in total
};

constexpr std::int32_t integrated_gpu = 1;
constexpr std::int32_t discrete_gpu = 2;

using CreateInstance = std::int32_t (*)(const InstanceCreateInfo*, const void*, Instance*);
using EnumeratePhysicalDevices = std::int32_t (*)(Instance, std::uint32_t*, PhysicalDevice*);
using GetPhysicalDeviceProperties = void (*)(PhysicalDevice, PhysicalDeviceProperties*);

} // namespace vk

// Loads the Vulkan driver and reports whether it has a GPU. The library and the instance stay
// alive, so that the driver is still loaded when Qt needs it.
bool load_vulkan_driver() {
    // Not linked, like in Qt: a system may have no Vulkan.
    void* library = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (library == nullptr) {
        return false;
    }
    const auto create = reinterpret_cast<vk::CreateInstance>(dlsym(library, "vkCreateInstance"));
    const auto enumerate = reinterpret_cast<vk::EnumeratePhysicalDevices>(
        dlsym(library, "vkEnumeratePhysicalDevices"));
    const auto properties = reinterpret_cast<vk::GetPhysicalDeviceProperties>(
        dlsym(library, "vkGetPhysicalDeviceProperties"));
    const vk::InstanceCreateInfo info;
    vk::Instance instance = nullptr;
    if (create == nullptr || enumerate == nullptr || properties == nullptr ||
        create(&info, nullptr, &instance) != 0) {
        return false;
    }
    std::uint32_t count = 0;
    enumerate(instance, &count, nullptr);
    std::vector<vk::PhysicalDevice> devices(count);
    if (count == 0 || enumerate(instance, &count, devices.data()) != 0) {
        return false;
    }
    const bool usable = std::ranges::any_of(devices, [&](vk::PhysicalDevice device) {
        vk::PhysicalDeviceProperties found{};
        properties(device, &found);
        return found.type == vk::integrated_gpu || found.type == vk::discrete_gpu;
    });
    trace::mark("vulkan_ready");
    return usable;
}

// Loads the EGL driver, which for Mesa includes LLVM. The display is not the one that
// Qt uses, and stays alive so that the driver is not unloaded.
void load_opengl_driver() {
    const char* extensions = eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS);
    if (extensions == nullptr ||
        !std::string_view(extensions).contains("EGL_MESA_platform_surfaceless")) {
        return;
    }
    EGLDisplay display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, nullptr, nullptr);
    if (display != EGL_NO_DISPLAY) {
        eglInitialize(display, nullptr, nullptr);
    }
    trace::mark("opengl_ready");
}

} // namespace

WarmUp::WarmUp()
    : fonts_([this] {
          FcInit();
          application_created_.acquire();
          QFontDatabase::hasFamily(QStringLiteral("monospace")); // fills the database of Qt
          QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/Nunito.ttf"));
          // The search for the fonts that replace missing characters takes the most time. All
          // threads share its results.
          for (const char* family : {"Nunito", "monospace"}) {
              std::ignore = QFontMetricsF(QFont(QString::fromLatin1(family))).ascent();
          }
          trace::mark("fonts_ready");
          fonts_ready_.release();
          // Comments and headings. The main thread needs them a little later.
          QFont font(QStringLiteral("monospace"));
          font.setItalic(true);
          std::ignore = QFontMetricsF(font).ascent();
          font.setItalic(false);
          font.setBold(true);
          std::ignore = QFontMetricsF(font).ascent();
      }) {}

void WarmUp::applicationCreated() {
    application_created_.release();
    const QByteArray backend = qgetenv("QSG_RHI_BACKEND");
    if (!qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND")) {
        return; // software drawing
    }
    if (backend.isEmpty() || backend == "vulkan") {
        vulkan_usable_ = std::async(std::launch::async, load_vulkan_driver);
    } else {
        opengl_ = std::jthread(load_opengl_driver);
    }
}

void WarmUp::waitForFonts() {
    fonts_ready_.acquire();
}

void WarmUp::chooseGraphicsApi() {
    if (vulkan_usable_.valid() && qEnvironmentVariableIsEmpty("QSG_RHI_BACKEND")) {
        QQuickWindow::setGraphicsApi(vulkan_usable_.get() ? QSGRendererInterface::Vulkan
                                                          : QSGRendererInterface::OpenGL);
    }
}

} // namespace ord
