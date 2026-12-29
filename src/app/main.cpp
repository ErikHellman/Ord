// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "editor_view.h"
#include "startup_trace.h"
#include "window_frame.h"

#ifdef ORD_BENCH_HOOKS
#include "bench_driver.h"
#endif

#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>

#include <cstdio>
#include <future>
#include <string_view>

namespace {

struct Options {
    const char* file = nullptr;
    bool dark = false;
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

void choose_text_rendering() {
    const QByteArray name = qgetenv("ORD_TEXT_RENDER");
    if (name == "native") {
        QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
    } else if (name == "curve") {
        QQuickWindow::setTextRenderType(QQuickWindow::CurveTextRendering);
    } else if (name == "qt") {
        QQuickWindow::setTextRenderType(QQuickWindow::QtTextRendering);
    }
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
                             auto text = ord::load_file(path);
                             ord::trace::mark("file_loaded");
                             return text;
                         })
            : std::async(std::launch::deferred, [] { return ord::LoadedFile(); });

    // Keeps Qt from loading the platform theme plugin of the desktop, which pulls in
    // GTK or the KDE libraries. Desktop settings will come from the portal.
    QGuiApplication::setDesktopSettingsAware(false);
    QGuiApplication::setApplicationName(QStringLiteral("ord"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Ord"));
    QGuiApplication::setDesktopFileName(QStringLiteral("ord"));
    const QGuiApplication application(argc, argv);
    ord::trace::mark("application");

    choose_text_rendering();
    QQuickWindow::setDefaultAlphaBuffer(ord::WindowFrame::desktopFloats());

    QQmlEngine engine;
    ord::trace::mark("qml_engine");
    QQmlComponent component(&engine, QStringLiteral("Ord"), QStringLiteral("Main"));
    ord::trace::mark("qml_loaded");
    const QString name = options.file != nullptr
                             ? QFileInfo(QString::fromLocal8Bit(options.file)).fileName()
                             : QStringLiteral("Untitled");
    const std::unique_ptr<QObject> root(component.createWithInitialProperties(
        {{QStringLiteral("dark"), options.dark}, {QStringLiteral("fileName"), name}}));
    auto* window = qobject_cast<QQuickWindow*>(root.get());
    if (window == nullptr) {
        qCritical("%s", qPrintable(component.errorString()));
        return 1;
    }
    ord::trace::mark("window_created");

    auto* editor = window->property("editor").value<ord::EditorView*>();
    if (file.wait_for(std::chrono::seconds(0)) == std::future_status::deferred) {
        editor->setText({});
    } else {
        editor->open(std::move(file));
    }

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
#endif

    window->show();
    ord::trace::mark("shown");
    return QGuiApplication::exec();
}
