// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "bench_driver.h"

#include "editor_view.h"
#include "startup_trace.h"
#include "workspace.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQuickWindow>
#include <QTimer>
#include <qguiapplication_platform.h>
#include <qpa/qplatformwindow_p.h>
#include <qpa/qwindowsysteminterface.h>

#include <presentation-time-client-protocol.h>
#include <wayland-client.h>

#include <cstdio>
#include <ctime>
#include <deque>
#include <mutex>
#include <print>
#include <random>
#include <vector>

namespace ord {
namespace {

// Asks the compositor when each frame was shown. Uses an event queue of its own, so
// that it does not mix with the events of Qt.
class Presentation {
public:
    // `shown` gets the token of request() and a CLOCK_MONOTONIC time, or 0 if the
    // frame was never shown. It is called by dispatch().
    using Callback = std::function<void(std::uint64_t token, std::int64_t time)>;

    Presentation(QQuickWindow* window, Callback shown) : shown_(std::move(shown)) {
        auto* application = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
        auto* native = window->nativeInterface<QNativeInterface::Private::QWaylandWindow>();
        if (application == nullptr || native == nullptr) {
            return;
        }
        window_ = native;
        display_ = application->display();
        queue_ = wl_display_create_queue(display_);
        auto* wrapper = static_cast<wl_display*>(wl_proxy_create_wrapper(display_));
        wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapper), queue_);
        registry_ = wl_display_get_registry(wrapper);
        wl_proxy_wrapper_destroy(wrapper);
        static constexpr wl_registry_listener listener{
            .global =
                [](void* data, wl_registry* registry, std::uint32_t name, const char* interface,
                   std::uint32_t) {
                    if (std::string_view(interface) == wp_presentation_interface.name) {
                        static_cast<Presentation*>(data)->presentation_ =
                            static_cast<wp_presentation*>(
                                wl_registry_bind(registry, name, &wp_presentation_interface, 1));
                    }
                },
            .global_remove = [](void*, wl_registry*, std::uint32_t) {}};
        wl_registry_add_listener(registry_, &listener, this);
        wl_display_roundtrip_queue(display_, queue_);
        if (presentation_ != nullptr) {
            static constexpr wp_presentation_listener clock_listener{
                .clock_id = [](void* data, wp_presentation*, std::uint32_t clock) {
                    static_cast<Presentation*>(data)->clock_ = static_cast<clockid_t>(clock);
                }};
            wp_presentation_add_listener(presentation_, &clock_listener, this);
            wl_display_roundtrip_queue(display_, queue_);
        }
    }

    bool available() const { return presentation_ != nullptr; }

    // Tracks the next commit of the window. Call it on the render thread before the swap.
    void request(std::uint64_t token) {
        if (!available() || window_->surface() == nullptr) {
            return;
        }
        static constexpr wp_presentation_feedback_listener listener{
            .sync_output = [](void*, struct wp_presentation_feedback*, wl_output*) {},
            .presented =
                [](void* data, struct wp_presentation_feedback* feedback, std::uint32_t high,
                   std::uint32_t low, std::uint32_t nanoseconds, std::uint32_t, std::uint32_t,
                   std::uint32_t, std::uint32_t) {
                    const auto seconds =
                        static_cast<std::int64_t>((std::uint64_t{high} << 32U) | low);
                    finish(data, feedback, (seconds * 1'000'000'000) + nanoseconds);
                },
            .discarded =
                [](void* data, struct wp_presentation_feedback* feedback) {
                    finish(data, feedback, 0);
                }};
        struct wp_presentation_feedback* feedback =
            wp_presentation_feedback(presentation_, window_->surface());
        wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(feedback), queue_);
        wp_presentation_feedback_add_listener(feedback, &listener,
                                              new Request{.owner = this, .token = token});
    }

    // Qt reads the socket; this handles what has arrived for our queue.
    void dispatch() {
        if (available()) {
            wl_display_dispatch_queue_pending(display_, queue_);
        }
    }

private:
    struct Request {
        Presentation* owner;
        std::uint64_t token;
    };
    static void finish(void* data, struct wp_presentation_feedback* feedback, std::int64_t time) {
        const std::unique_ptr<Request> request(static_cast<Request*>(data));
        request->owner->shown_(request->token, time != 0 ? request->owner->monotonic(time) : 0);
        wp_presentation_feedback_destroy(feedback);
    }

    // The compositor chooses its clock. Headless Weston uses CLOCK_MONOTONIC_RAW.
    std::int64_t monotonic(std::int64_t time) const {
        timespec now{};
        clock_gettime(clock_, &now);
        const std::int64_t their_now = (std::int64_t{now.tv_sec} * 1'000'000'000) + now.tv_nsec;
        return time + trace::now_ns() - their_now;
    }

    clockid_t clock_ = CLOCK_MONOTONIC;
    Callback shown_;
    QNativeInterface::Private::QWaylandWindow* window_ = nullptr;
    wl_display* display_ = nullptr;
    wl_event_queue* queue_ = nullptr;
    wl_registry* registry_ = nullptr;
    wp_presentation* presentation_ = nullptr;
};

double milliseconds(std::int64_t nanoseconds) {
    return static_cast<double>(nanoseconds) / 1e6;
}

// Quits after the first frame with text is on the screen.
class Startup : public BenchDriver {
public:
    Startup(QQuickWindow* window, EditorView* editor)
        : presentation_(window, [this](std::uint64_t, std::int64_t time) {
              if (time == 0 || std::exchange(shown_, true)) {
                  return; // replaced by a newer frame before it was shown
              }
              std::println(stderr, "ord-trace first_text_presented {:.3f}",
                           milliseconds(time - trace::origin()));
              QCoreApplication::exit(); // without the question about unsaved text
          }) {
        QObject::connect(
            window, &QQuickWindow::afterRendering, editor,
            [this, editor] {
                if (editor->drawnRevision() > 0) {
                    presentation_.request(0);
                }
            },
            Qt::DirectConnection);
        QObject::connect(&poll_, &QTimer::timeout, [this] { presentation_.dispatch(); });
        poll_.start(2);
        QTimer::singleShot(5000, qGuiApp, [] {
            std::fputs("ord-bench no presentation feedback\n", stderr);
            QCoreApplication::exit(); // without the question about unsaved text
        });
    }

private:
    Presentation presentation_;
    QTimer poll_;
    bool shown_ = false;
};

// Sends keys at moments that are not in step with the display, and measures when the
// frame with the result is swapped and shown.
class Typing : public BenchDriver {
public:
    // With `pauses`, the keys come in bursts of three after 1.2 s without a key.
    Typing(QQuickWindow* window, EditorView* editor, bool pauses)
        : window_(window), editor_(editor), pauses_(pauses),
          presentation_(window, [this](std::uint64_t token, std::int64_t time) {
              shown_.push_back({.revision = token, .time = time});
          }) {
        QObject::connect(
            window, &QQuickWindow::afterAnimating, editor,
            [this] { frame_start_ = trace::now_ns(); }, Qt::DirectConnection);
        QObject::connect(
            window, &QQuickWindow::beforeSynchronizing, editor,
            [this] { frame_begun_ = trace::now_ns(); }, Qt::DirectConnection);
        QObject::connect(
            window, &QQuickWindow::afterRendering, editor,
            [this] { presentation_.request(editor_->drawnRevision()); }, Qt::DirectConnection);
        QObject::connect(
            window, &QQuickWindow::frameSwapped, editor,
            [this] {
                const std::int64_t now = trace::now_ns();
                const std::scoped_lock lock(mutex_);
                swaps_.push_back({editor_->drawnRevision(), now, frame_start_, frame_begun_});
            },
            Qt::DirectConnection);
        timer_.setSingleShot(true);
        timer_.setTimerType(Qt::PreciseTimer);
        QObject::connect(&timer_, &QTimer::timeout, [this] { next(); });
        timer_.start(1500);
    }

private:
    struct Event {
        std::uint64_t revision;
        std::int64_t time;
        std::int64_t start = 0; // when the frame was started
        std::int64_t begun = 0; // when the driver had an image to draw to
    };
    struct Key {
        std::uint64_t revision;
        std::int64_t sent;
        std::int64_t handled;
    };
    static constexpr std::size_t key_count = 200;
    static constexpr std::size_t pause_key_count = 36;

    void next() {
        presentation_.dispatch();
        if (keys_.empty()) {
            if (editor_->revision() == 0) { // still loading
                timer_.start(100);
                return;
            }
            editor_->setCaret(
                editor_->buffer().text().line_start(editor_->buffer().text().line_count() / 2));
        }
        if (keys_.size() == (pauses_ ? pause_key_count : key_count)) {
            QTimer::singleShot(300, qGuiApp, [this] {
                presentation_.dispatch();
                report();
                QCoreApplication::exit(); // without the question about unsaved text
            });
            return;
        }
        // A word, a space, and a new line now and then.
        const std::size_t index = keys_.size();
        const bool line = index % 40 == 39;
        const int code = line ? Qt::Key_Return : index % 6 == 5 ? Qt::Key_Space : Qt::Key_E;
        const QString text = line             ? QStringLiteral("\r")
                             : index % 6 == 5 ? QStringLiteral(" ")
                                              : QStringLiteral("e");
        const std::int64_t sent = trace::now_ns();
        QKeyEvent press(QEvent::KeyPress, code, Qt::NoModifier, text);
        // Without a keyboard, as in headless Weston, the window has no focus and drops keys.
        QObject* target = editor_;
        if (editor_->hasActiveFocus()) {
            target = window_;
        }
        QCoreApplication::sendEvent(target, &press);
        keys_.push_back({editor_->revision(), sent, trace::now_ns()});
        QKeyEvent release(QEvent::KeyRelease, code, Qt::NoModifier, text);
        QCoreApplication::sendEvent(target, &release);
        const bool pause = pauses_ && keys_.size() % 3 == 0;
        timer_.start(std::uniform_int_distribution(25, 75)(random_) + (pause ? 1200 : 0));
    }

    static Event first_at(const std::vector<Event>& events, std::uint64_t revision) {
        for (const Event& event : events) {
            if (event.revision >= revision && event.time != 0) {
                return event;
            }
        }
        return {};
    }

    void report() {
        const std::scoped_lock lock(mutex_);
        for (const Key& key : keys_) {
            const Event swap = first_at(swaps_, key.revision);
            const std::int64_t shown = first_at(shown_, key.revision).time;
            std::println(stderr, "ord-key {:.3f} {:.3f} {:.3f} {:.3f} {:.3f}",
                         milliseconds(key.handled - key.sent),
                         swap.time != 0 ? milliseconds(swap.time - key.sent) : -1.0,
                         shown != 0 ? milliseconds(shown - key.sent) : -1.0,
                         milliseconds(swap.start - key.sent), milliseconds(swap.begun - key.sent));
        }
    }

    QQuickWindow* window_;
    EditorView* editor_;
    bool pauses_;
    std::int64_t frame_start_ = 0;
    std::int64_t frame_begun_ = 0;
    std::mutex mutex_;
    std::vector<Event> swaps_; // written by the render thread
    std::vector<Event> shown_;
    std::vector<Key> keys_;
    Presentation presentation_;
    QTimer timer_;
    std::minstd_rand random_{42}; // NOLINT(bugprone-random-generator-seed): repeatable
};

// Scrolls a bit in every frame, and reports the time between frames.
class Scrolling : public BenchDriver {
public:
    Scrolling(QQuickWindow* window, EditorView* editor) : editor_(editor) {
        // Queued to the GUI thread, so each frame starts the next one.
        QObject::connect(
            window, &QQuickWindow::frameSwapped, editor, [this] { frame(); }, Qt::QueuedConnection);
        QObject::connect(
            window, &QQuickWindow::beforeSynchronizing, editor,
            [this] { work_start_ = trace::now_ns(); }, Qt::DirectConnection);
        QObject::connect(
            window, &QQuickWindow::afterRendering, editor,
            [this] {
                const std::int64_t now = trace::now_ns();
                const std::scoped_lock lock(mutex_);
                work_.push_back(now - work_start_);
            },
            Qt::DirectConnection);
        QObject::connect(
            window, &QQuickWindow::frameSwapped, editor,
            [this] {
                const std::int64_t now = trace::now_ns();
                const std::scoped_lock lock(mutex_);
                swaps_.push_back(now);
            },
            Qt::DirectConnection);
        QTimer::singleShot(1500, editor, [this] { start(); });
    }

private:
    static constexpr int frame_count = 400;

    void start() {
        if (editor_->revision() == 0) { // still loading
            QTimer::singleShot(100, editor_, [this] { start(); });
            return;
        }
        editor_->setCaret(editor_->buffer().text().size() / 2);
        const std::scoped_lock lock(mutex_);
        swaps_.clear();
        work_.clear();
        running_ = true;
        editor_->update();
    }

    void frame() {
        if (!running_) {
            return;
        }
        if (++frames_ > frame_count) {
            running_ = false;
            QTimer::singleShot(100, editor_, [this] {
                report();
                QCoreApplication::exit(); // without the question about unsaved text
            });
            return;
        }
        // Mostly smooth movement, and a jump now and then.
        const double lines = frames_ % 50 == 0 ? 5000 : 2.3;
        editor_->scrollTo(0, editor_->scrollY() + (lines * editor_->lineHeight()));
        editor_->update();
    }

    void report() {
        const std::scoped_lock lock(mutex_);
        for (std::size_t i = 1; i < swaps_.size(); ++i) {
            std::println(stderr, "ord-frame {:.3f} {:.3f}", milliseconds(swaps_[i] - swaps_[i - 1]),
                         i < work_.size() ? milliseconds(work_[i]) : 0.0);
        }
    }

    EditorView* editor_;
    std::mutex mutex_;
    std::vector<std::int64_t> swaps_; // written by the render thread, as is work_
    std::vector<std::int64_t> work_;
    std::int64_t work_start_ = 0;
    int frames_ = 0;
    bool running_ = false;
};

// Counts the frames of a window that nobody touches, for each second.
class Idle : public BenchDriver {
public:
    explicit Idle(QQuickWindow* window) {
        QObject::connect(
            window, &QQuickWindow::frameSwapped, window, [this] { ++frames_; },
            Qt::DirectConnection);
        QObject::connect(&timer_, &QTimer::timeout, [this] {
            std::println(stderr, "ord-idle {}", frames_.exchange(0));
            if (++seconds_ == 20) {
                QCoreApplication::exit(); // without the question about unsaved text
            }
        });
        timer_.start(1000);
    }

private:
    std::atomic<int> frames_ = 0;
    QTimer timer_;
    int seconds_ = 0;
};

// Steps through the window states, one each second, for checks of the frame.
class Frame : public BenchDriver {
public:
    explicit Frame(QQuickWindow* window) : window_(window) {
        QObject::connect(&timer_, &QTimer::timeout, [this] { next(); });
        timer_.start(1000);
    }

private:
    void next() {
        std::println(stderr, "ord-frame-state {} size {}x{} mask {}x{}", step_, window_->width(),
                     window_->height(), window_->mask().boundingRect().width(),
                     window_->mask().boundingRect().height());
        switch (step_++) {
        case 0:
            window_->showMaximized();
            break;
        case 1:
            window_->showNormal();
            break;
        case 2:
            window_->showFullScreen();
            break;
        case 3:
            window_->showNormal();
            break;
        default:
            QCoreApplication::exit(); // without the question about unsaved text
        }
    }

    QQuickWindow* window_;
    QTimer timer_;
    int step_ = 0;
};

// Presses Ctrl and a key that should end the program. It fails if the program still runs.
class Close : public BenchDriver {
public:
    Close(QQuickWindow* window, Qt::Key key) {
        QTimer::singleShot(500, window, [window, key] {
            for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
                // Through the platform layer, because shortcuts are handled there.
                QWindowSystemInterface::handleKeyEvent(window, type, key, Qt::ControlModifier);
            }
        });
        QTimer::singleShot(3000, qGuiApp, [] {
            std::fputs("ord-bench still running\n", stderr);
            QCoreApplication::exit(1);
        });
    }
};

} // namespace

std::unique_ptr<BenchDriver> BenchDriver::create(QQuickWindow* window, EditorView* editor) {
    // A large file asks how it opens. The benchmarks edit it.
    if (auto* workspace = window->property("workspace").value<Workspace*>();
        workspace != nullptr && qEnvironmentVariableIsSet("ORD_BENCH_EDIT")) {
        QObject::connect(
            workspace, &Workspace::questionChanged, workspace,
            [workspace] {
                if (!workspace->question().isEmpty()) {
                    workspace->answer(1, {});
                }
            },
            Qt::QueuedConnection);
    }
    const QByteArray scenario = qgetenv("ORD_BENCH");
    if (scenario == "startup") {
        window->create();
        return std::make_unique<Startup>(window, editor);
    }
    if (scenario == "typing" || scenario == "pauses") {
        window->create();
        return std::make_unique<Typing>(window, editor, scenario == "pauses");
    }
    if (scenario == "scrolling") {
        return std::make_unique<Scrolling>(window, editor);
    }
    if (scenario == "idle") {
        return std::make_unique<Idle>(window);
    }
    if (scenario == "ctrl+q" || scenario == "ctrl+w") {
        return std::make_unique<Close>(window, scenario == "ctrl+q" ? Qt::Key_Q : Qt::Key_W);
    }
    if (scenario == "frame") {
        return std::make_unique<Frame>(window);
    }
    return nullptr;
}

} // namespace ord
