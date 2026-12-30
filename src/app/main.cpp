// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "application.h"
#include "desktop_settings.h"
#include "editor_accessible.h"
#include "editor_view.h"
#include "instance.h"
#include "remotes.h"
#include "spoken.h"
#include "startup_trace.h"
#include "warm_up.h"
#include "window_frame.h"

#include "core/large_text.h"
#include "core/office.h"
#include "core/pdf.h"
#include "core/piped_input.h"

#ifdef ORD_BENCH_HOOKS
#include "bench_driver.h"
#include "script_driver.h"
#endif

#include <QAccessible>
#include <QEventLoop>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <functional>
#include <future>
#include <optional>
#include <sys/socket.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace {

// Native is the sharpest at scale 2 and has no color fringes, see docs/phase-0.md.
void choose_text_rendering() {
    const QByteArray name = qgetenv("ORD_TEXT_RENDER");
    QQuickWindow::setTextRenderType(name == "qt"      ? QQuickWindow::QtTextRendering
                                    : name == "curve" ? QQuickWindow::CurveTextRendering
                                                      : QQuickWindow::NativeTextRendering);
}

// The modules for the syntax colors and the library for PDFs are beside the program, installed or
// in the build folder.
void find_modules() {
    std::error_code error;
    const auto program = std::filesystem::read_symlink("/proc/self/exe", error).parent_path();
    for (const char* folder :
         {"../lib/ord/grammars", "../lib64/ord/grammars", "../../lib/ord/grammars"}) {
        if (std::filesystem::exists(program / folder, error)) {
            ord::Grammar::set_folder(program / folder);
            ord::Pdf::set_library(program / folder / "../libpdfium.so");
            const auto cache =
                QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
            ord::set_office_tools(
                {.program = program / folder / "../ord-office",
                 .libreoffice = {},
                 .profile = std::filesystem::path(cache.toStdString()) / "ord" / "libreoffice"});
            ord::Remotes::setTools(
                {.ssh = {"ssh"}, .askpass = program / folder / "../ord-askpass", .runtime = {}});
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

// Measurements and scripts of tests need a process of their own.
bool for_tests() {
#ifdef ORD_BENCH_HOOKS
    return qEnvironmentVariableIsSet("ORD_BENCH") || qEnvironmentVariableIsSet("ORD_SCRIPT") ||
           ord::trace::enabled();
#else
    return false;
#endif
}

// Where the program goes on, and the command that started it.
struct Start {
    std::unique_ptr<ord::Instance> instance;
    std::shared_ptr<ord::Caller> caller;
    std::optional<int> exit_code; // there is nothing more to do in this process
};

// Gives the request to an Ord that runs. If there is none, this process becomes it. A command
// in a terminal goes on as another process, so that the terminal is free again.
Start start(const ord::CommandLine& line) {
    Start result;
    if (!line.separate && !for_tests()) {
        const std::filesystem::path socket = ord::Instance::default_socket();
        constexpr int tries = 50;
        for (int i = 0; i < tries && !socket.empty(); ++i) {
            result.exit_code = ord::Instance::forward(socket, line.request);
            if (result.exit_code) {
                return result;
            }
            result.instance = ord::Instance::claim(socket);
            if (result.instance != nullptr) {
                break;
            }
            // Another Ord starts or ends at this moment.
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    const bool terminal =
        ::isatty(STDIN_FILENO) == 1 || ::isatty(STDOUT_FILENO) == 1 || ::isatty(STDERR_FILENO) == 1;
    if (!line.request.wait && (!terminal || for_tests())) {
        return result;
    }
    std::array<int, 2> ends{};
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends.data()) != 0) {
        return result;
    }
    ord::Descriptor ours(ends[0]);
    ord::Descriptor theirs(ends[1]);
    const pid_t child = ::fork();
    if (child == 0) {
        ::setsid();
        result.caller = std::make_shared<ord::Caller>(std::move(theirs));
        return result;
    }
    if (child < 0) {
        return result;
    }
    theirs.reset();
    if (result.instance != nullptr) {
        result.instance->leave();
        result.instance.reset();
    }
    result.exit_code = ord::wait_for_answer(ours.get(), line.request.wait);
    if (!result.exit_code) { // it ended before there was a window
        int status = 0;
        ::waitpid(child, &status, 0);
        result.exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : EXIT_FAILURE;
    }
    return result;
}

// The logout or the shutdown of the computer
class EndSignals {
public:
    explicit EndSignals(const std::function<void()>& ended) {
        if (::pipe2(ends_.data(), O_CLOEXEC | O_NONBLOCK) != 0) {
            return;
        }
        notifier_ = std::make_unique<QSocketNotifier>(ends_[0], QSocketNotifier::Read);
        QObject::connect(notifier_.get(), &QSocketNotifier::activated, notifier_.get(), ended);
        struct sigaction action{};
        action.sa_handler = [](int) { std::ignore = ::write(ends_[1], "x", 1); };
        action.sa_flags = static_cast<int>(SA_RESETHAND); // the second one ends the program at once
        for (const int signal : {SIGTERM, SIGINT, SIGHUP}) {
            ::sigaction(signal, &action, nullptr);
        }
    }

private:
    static inline std::array<int, 2> ends_{-1, -1};
    std::unique_ptr<QSocketNotifier> notifier_;
};

// The end of the program without the destructors of Qt
struct LeaveAtOnce {
    mutable std::optional<int> code;
    LeaveAtOnce() = default;
    ~LeaveAtOnce() {
        if (code) {
            std::fflush(nullptr);
            ::_exit(*code);
        }
    }
    LeaveAtOnce(const LeaveAtOnce&) = delete;
    LeaveAtOnce& operator=(const LeaveAtOnce&) = delete;
};

// The terminal can close now, and a program that reads our output does not wait for us.
void leave_terminal() {
    const ord::Descriptor nothing(::open("/dev/null", O_RDWR | O_CLOEXEC)); // NOLINT(*-vararg)
    for (const int stream : {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO}) {
        ::dup2(nothing.get(), stream);
    }
}

} // namespace

int main(int argc, char** argv) {
    ord::trace::begin();
    std::error_code error;
    const std::span<char*> arguments(argv, static_cast<std::size_t>(argc));
    ord::CommandLine options = ord::parse_command_line(
        std::vector<const char*>(arguments.begin() + (argc > 0 ? 1 : 0), arguments.end()),
        std::filesystem::current_path(error));
    if (!options.error.empty()) {
        std::fputs((options.error + "\nTry “ord --help”.\n").c_str(), stderr);
        return 2;
    }
    if (options.help || options.version) {
        const std::string_view answer =
            options.help ? ord::command_line_help : "Ord " ORD_VERSION "\n";
        std::fwrite(answer.data(), 1, answer.size(), stdout);
        return 0;
    }
    if (options.read_input) {
        ord::PipedInput input = ord::read_piped_input(STDIN_FILENO);
        if (input.stream.empty()) {
            options.request.text = std::move(input.text);
        } else {
            options.request.stream = std::move(input.stream);
        }
    }
    options.request.activation_token = qgetenv("XDG_ACTIVATION_TOKEN").toStdString();
    Start process = start(options);
    if (process.exit_code) {
        return *process.exit_code;
    }
    std::vector<ord::Target>& targets = options.request.targets;
    // The files come first, and a folder has a window of its own.
    const auto is_folder = [&error](const ord::Target& target) {
        return !ord::is_remote(target.file) && std::filesystem::is_directory(target.file, error);
    };
    std::ranges::stable_partition(targets, std::not_fn(is_folder));
    // The window asks how a large one opens.
    const bool is_large = !targets.empty() && ord::is_large_file(targets.front().file);
    const bool is_remote = !targets.empty() && ord::is_remote(targets.front().file);
    const bool has_file =
        !targets.empty() && !is_folder(targets.front()) && !is_large && !is_remote;

    // The file is read while Qt starts.
    std::future<ord::LoadedFile> file =
        has_file ? std::async(std::launch::async,
                              [path = targets.front().file] {
                                  auto content = ord::load_file(path);
                                  ord::trace::mark("file_loaded");
                                  return content;
                              })
                 : std::async(std::launch::deferred, [] { return ord::LoadedFile(); });

    ord::WarmUp warm_up;
    find_modules();

    // Keeps Qt from loading the platform theme plugin of the desktop, which pulls in
    // GTK or the KDE libraries. Desktop settings will come from the portal.
    QGuiApplication::setDesktopSettingsAware(false);
    QGuiApplication::setApplicationName(QStringLiteral("ord"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Ord"));
    QGuiApplication::setDesktopFileName(QStringLiteral("ord"));
    const QGuiApplication application(argc, argv);
    ord::trace::mark("application");
    const LeaveAtOnce leave; // after all of Ord, and before the end of Qt
    warm_up.applicationCreated();
    ord::DesktopSettings settings;
    if (options.dark.has_value()) {
        settings.forceDark(*options.dark);
    }
    ord::Application ord_application(settings);
    ord_application.keepSession(process.instance != nullptr ||
                                qEnvironmentVariableIsSet("ORD_SESSION"));
    const ord::Session session = ord_application.startSession(options.request);
    const ord::Session::Window& front = session.windows.back();

    // The first item with a role connects to the accessibility bus, which takes some milliseconds.
    // It is not necessary for the first frame: a screen reader asks for the items later.
    ord::EditorAccessible::install();
    ord::SpokenAccessible::install();
    QAccessible::installUpdateHandler([](QAccessibleEvent* /*event*/) {});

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
    // Connects to the accessibility bus. This thread waits for the fonts now anyway.
    QAccessible::isActive();
    warm_up.waitForFonts();
    ord_application.loadFonts();
    ord::trace::mark("fonts_loaded");
    ord_application.waitUntilLoaded();
    ord::trace::mark("qml_loaded");
    warm_up.chooseGraphicsApi();
    settings.waitFor(std::chrono::milliseconds(40));

    std::unique_ptr<ord::Document> document;
    if (has_file) {
        document = std::make_unique<ord::Document>(&ord_application.storage());
        document->showPlace(targets.front().line, targets.front().column);
        document->open(targets.front().file, std::move(file));
        if (options.request.wait) {
            document->keep(process.caller);
        }
    }
    QQuickWindow* window = ord_application.openWindow(front, std::move(document));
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

    if (targets.size() > 1 || is_large || is_remote || options.request.text ||
        !options.request.stream.empty()) {
        ord_application.openRest(window, options.request,
                                 options.request.wait ? process.caller : nullptr);
    }
    front.maximized ? window->showMaximized() : window->show();
    ord::trace::mark("shown");
    wait_for_first_frame(window);
    QAccessible::installUpdateHandler(nullptr);
    // From the icon theme, or the one inside Ord when it is not installed. It is not necessary for
    // the first frame, and drawing it takes some milliseconds.
    QGuiApplication::setWindowIcon(
        QIcon::fromTheme(QStringLiteral("ord"), QIcon(QStringLiteral(":/icon/ord.svg"))));
    settings.watch();
    ord_application.restoreRest(session, window);
    ord_application.telemetry().begin();
    const EndSignals end_signals([&ord_application] { ord_application.quitAtOnce(); });
    if (process.caller != nullptr) {
        process.caller->opened();
        process.caller.reset();
        leave_terminal();
    }
    if (process.instance != nullptr) {
        process.instance->listen([&ord_application](const ord::OpenRequest& request,
                                                    const std::shared_ptr<ord::Caller>& caller) {
            ord_application.open(request, request.wait ? caller : nullptr);
        });
    }
    const int code = QGuiApplication::exec();
    if (!ord_application.telemetry().finish()) {
        // The rest waits on the disk. Qt would wait here until the network answers.
        leave.code = code;
    }
    return code;
}
