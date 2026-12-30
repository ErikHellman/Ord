// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "application.h"
#include "desktop_settings.h"
#include "editor_view.h"
#include "startup_trace.h"
#include "warm_up.h"
#include "window_frame.h"

#ifdef ORD_BENCH_HOOKS
#include "bench_driver.h"
#include "script_driver.h"
#endif

#include <QEventLoop>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QTimer>

#include <cstdio>
#include <filesystem>
#include <future>
#include <optional>
#include <string_view>

namespace {

struct Options {
    const char* file = nullptr;
    std::optional<bool> dark; // follows the desktop if not set
    bool valid = true;
};

Options parse(std::span<char*> arguments) {
    Options options;
    for (const char* argument : arguments.subspan(std::min<std::size_t>(1, arguments.size()))) {
        const std::string_view value(argument);
        if (value == "--dark") {
            options.dark = true;
        } else if (value == "--light") {
            options.dark = false;
        } else if (value.starts_with("--") || options.file != nullptr) {
            options.valid = false;
        } else {
            options.file = argument;
        }
    }
    return options;
}

// Native is the sharpest at scale 2 and has no color fringes, see docs/phase-0.md.
void choose_text_rendering() {
    const QByteArray name = qgetenv("ORD_TEXT_RENDER");
    QQuickWindow::setTextRenderType(name == "qt"      ? QQuickWindow::QtTextRendering
                                    : name == "curve" ? QQuickWindow::CurveTextRendering
                                                      : QQuickWindow::NativeTextRendering);
}

// The modules for the syntax colors are beside the program, installed or in the build folder.
void find_grammars() {
    std::error_code error;
    const auto program = std::filesystem::read_symlink("/proc/self/exe", error).parent_path();
    for (const char* folder :
         {"../lib/ord/grammars", "../lib64/ord/grammars", "../../lib/ord/grammars"}) {
        if (std::filesystem::exists(program / folder, error)) {
            ord::Grammar::set_folder(program / folder);
            return;
        }
    }
}

// QGuiApplication::exec() starts with blocking D-Bus calls for accessibility. Nobody can
// use the window yet, so the first frame goes before them.
void wait_for_first_frame(QQuickWindow* window) {
    QEventLoop loop;
    QObject::connect(window, &QQuickWindow::frameSwapped, &loop, &QEventLoop::quit);
    QObject::connect(window, &QWindow::visibleChanged, &loop, &QEventLoop::quit);
    // A window on another workspace may not get a frame.
    QTimer::singleShot(std::chrono::milliseconds(500), &loop, &QEventLoop::quit);
    loop.exec();
}

} // namespace

int main(int argc, char** argv) {
    ord::trace::begin();
    const Options options = parse({argv, static_cast<std::size_t>(argc)});
    if (!options.valid) {
        std::fputs("Usage: ord [--light|--dark] [file]\n", stderr);
        return 2;
    }

    // The file is read while Qt starts.
    std::future<ord::LoadedFile> file =
        options.file != nullptr
            ? std::async(std::launch::async,
                         [path = std::string(options.file)] {
                             auto content = ord::load_file(path);
                             ord::trace::mark("file_loaded");
                             return content;
                         })
            : std::async(std::launch::deferred, [] { return ord::LoadedFile(); });

    ord::WarmUp warm_up;
    find_grammars();

    // Keeps Qt from loading the platform theme plugin of the desktop, which pulls in
    // GTK or the KDE libraries. Desktop settings will come from the portal.
    QGuiApplication::setDesktopSettingsAware(false);
    QGuiApplication::setApplicationName(QStringLiteral("ord"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Ord"));
    QGuiApplication::setDesktopFileName(QStringLiteral("ord"));
    const QGuiApplication application(argc, argv);
    ord::trace::mark("application");
    warm_up.applicationCreated();
    ord::DesktopSettings settings;
    if (options.dark.has_value()) {
        settings.forceDark(*options.dark);
    }
    ord::Application ord_application(settings);

    choose_text_rendering();
    // The threaded loop of Qt keeps a queue of frames while something moves, which shows a key
    // press one frame later. Drawing takes less than 1 ms, so it does not need a thread.
    if (qEnvironmentVariableIsEmpty("QSG_RENDER_LOOP")) {
        qputenv("QSG_RENDER_LOOP", "basic");
    }
    // Saves 15 MB of graphics memory. The scene is flat and drawn from back to front.
    // QQuickGraphicsConfiguration can only stop the use of the buffer, not its allocation.
    if (qEnvironmentVariableIsEmpty("QSG_NO_DEPTH_BUFFER")) {
        qputenv("QSG_NO_DEPTH_BUFFER", "1");
    }
    QQuickWindow::setDefaultAlphaBuffer(ord::WindowFrame::desktopFloats());

    QQmlEngine engine;
    ord::trace::mark("qml_engine");
    ord_application.load(engine);
    ord::trace::mark("qml_loaded");
    warm_up.chooseGraphicsApi();
    settings.waitFor(std::chrono::milliseconds(40));
    QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/Nunito.ttf"));
    ord::trace::mark("interface_font");

    auto document = std::make_unique<ord::Document>(&ord_application.storage());
    if (options.file == nullptr) {
        document->create();
    } else {
        std::error_code error;
        const auto path = std::filesystem::absolute(options.file, error).lexically_normal();
        document->open(error ? options.file : path, std::move(file));
    }
    QQuickWindow* window = ord_application.openWindow(std::move(document));
    if (window == nullptr) {
        return 1;
    }
    ord::EditorView* editor = ord::Application::editorOf(window);
    ord::trace::mark("window_created");

    if (ord::trace::enabled()) {
        // On the render thread, directly after the frame is given to the compositor.
        QObject::connect(
            window, &QQuickWindow::frameSwapped, editor,
            [editor, first = true, reported = false] mutable {
                if (std::exchange(first, false)) {
                    ord::trace::mark("first_frame");
                }
                if (editor->drawnRevision() > 0 && !std::exchange(reported, true)) {
                    ord::trace::mark("first_text_frame");
                    ord::trace::report();
                }
            },
            Qt::DirectConnection);
    }
#ifdef ORD_BENCH_HOOKS
    const auto bench = ord::BenchDriver::create(window, editor);
    ord::ScriptDriver::create(&ord_application);
#endif

    window->show();
    ord::trace::mark("shown");
    wait_for_first_frame(window);
    settings.watch();
    ord_application.recover(window);
    return QGuiApplication::exec();
}
