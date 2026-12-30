// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "application.h"

#include "count_use.h"
#include "instance.h"

#include "core/large_text.h"

#include <QCoreApplication>
#include <QQuickWindow>

#include <algorithm>

// The windows and tabs that come back at the next launch, and what happens at a quit.
namespace ord {

namespace {

constexpr int write_delay_ms = 1000;
constexpr int progress_delay_ms = 500;

} // namespace

Session Application::startSession(const OpenRequest& request) {
    Session session;
    const Settings::Reopen reopen = settings_.reopen();
    const bool alone = request.targets.empty() && !request.text && request.stream.empty();
    if (keeps_session_ &&
        (reopen == Settings::Reopen::AllTabs || (reopen == Settings::Reopen::LastFile && alone))) {
        session = storage_.readSession().value_or(Session());
    }
    std::error_code error;
    for (Session::Window& window : session.windows) {
        if (reopen == Settings::Reopen::LastFile) {
            window.beside.reset();
            if (!window.tabs.empty()) {
                window.tabs = {window.tabs[window.current]};
                window.tabs[0].copy.clear();
                window.current = 0;
            }
        }
        // A file that is gone comes back only with its unsaved text.
        for (std::size_t i = window.tabs.size(); i-- > 0;) {
            const Session::Tab& tab = window.tabs[i];
            if (tab.copy.empty() && !is_remote(tab.file) &&
                !std::filesystem::exists(tab.file, error)) {
                window.remove(i);
            }
        }
        if (!window.folder.empty() && !is_remote(window.folder) &&
            !std::filesystem::is_directory(window.folder, error)) {
            window.folder.clear();
        }
    }
    std::erase_if(session.windows, [](const Session::Window& window) {
        return window.tabs.empty() && window.folder.empty();
    });
    if (reopen == Settings::Reopen::LastFile && session.windows.size() > 1) {
        session.windows = {session.windows.back()};
    }

    const auto folder = std::ranges::find_if(request.targets, [&](const Target& target) {
        return !is_remote(target.file) && std::filesystem::is_directory(target.file, error);
    });
    if (folder != request.targets.end()) {
        const auto same =
            std::ranges::find(session.windows, folder->file, &Session::Window::folder);
        if (same != session.windows.end()) {
            std::rotate(same, same + 1, session.windows.end()); // to the front
        } else {
            session.windows.push_back({.folder = folder->file});
            count_use("folder_open");
        }
    } else if (request.new_window || session.windows.empty()) {
        session.windows.emplace_back();
    }
    return session;
}

void Application::restoreRest(const Session& session, QQuickWindow* front) {
    for (std::size_t i = 0; i + 1 < session.windows.size(); ++i) {
        const Session::Window& window = session.windows[i];
        if (QQuickWindow* opened = openWindow(window, nullptr)) {
            window.maximized ? opened->showMaximized() : opened->show();
        }
    }
    if (session.windows.size() > 1) {
        // The one that the user saw last is in front again.
        std::ranges::rotate(windows_, windows_.begin() + 1);
        front->raise();
        front->requestActivate();
        front_ = front;
    }
    recover(front);
    for (const Window& window : windows_) {
        window.workspace->endRestore();
    }
    records_session_ = keeps_session_;
    noteSession();
}

Session Application::sessionNow() const {
    Session session;
    std::optional<std::size_t> front;
    for (const Window& window : windows_) {
        Session::Window entry = window.workspace->sessionWindow();
        if (entry.tabs.empty() && entry.folder.empty()) {
            continue;
        }
        entry.maximized = window.window->windowStates().testFlag(Qt::WindowMaximized);
        if (!entry.maximized && !window.window->windowStates().testFlag(Qt::WindowFullScreen)) {
            entry.width = window.window->width();
            entry.height = window.window->height();
        }
        session.windows.push_back(std::move(entry));
        if (window.window.get() == front_) {
            front = session.windows.size() - 1;
        }
    }
    if (front) { // it is the last one
        const auto at = session.windows.begin() + static_cast<std::ptrdiff_t>(*front);
        std::rotate(at, at + 1, session.windows.end());
    }
    return session;
}

void Application::noteSession() {
    if (records_session_ && !leaving_) {
        session_timer_.start(write_delay_ms, this);
    }
}

void Application::writeSession() {
    session_timer_.stop();
    if (!records_session_) {
        return;
    }
    Session session = sessionNow();
    // “Last file” is the last one that showed, also after its tab closed.
    if (session.windows.empty() && settings_.reopen() == Settings::Reopen::LastFile) {
        return;
    }
    storage_.rememberSession(std::move(session));
}

void Application::timerEvent(QTimerEvent* event) {
    if (event->timerId() == session_timer_.timerId()) {
        writeSession();
    }
}

void Application::quit() {
    if (leaving_) {
        return;
    }
    leaving_ = true;
    if (!records_session_ || settings_.reopen() != Settings::Reopen::AllTabs) {
        writeSession();
        closeNextWindow();
        return;
    }
    keepTexts([this](bool /*all*/) {
        writeSession();
        closeNextWindow(); // asks about those that could not be kept
    });
}

void Application::quitAtOnce() {
    Caller::stopAnswers();
    leaving_ = true;
    keepTexts([this](bool /*all*/) {
        writeSession();
        QCoreApplication::quit();
    });
}

// Writes all unsaved texts for the next launch.
void Application::keepTexts(const std::function<void(bool all)>& then) {
    struct Work {
        std::size_t left = 1;
        bool all = true;
        bool cancelled = false;
        QPointer<Workspace> tells;
    };
    const auto work = std::make_shared<Work>();
    const auto done = [work, then](bool good) {
        work->all = work->all && good;
        if (--work->left == 0 && !work->cancelled) {
            if (work->tells != nullptr) {
                work->tells->endProgress();
            }
            then(work->all);
        }
    };
    for (const Window& window : windows_) {
        window.workspace->rememberPlaces();
        for (int i = 0; i < window.workspace->count(); ++i) {
            Document* document = window.workspace->documentAt(i);
            if (!document->modified()) {
                continue;
            }
            if (document->isPassing()) { // a command waits for the user's answer
                work->all = false;
                continue;
            }
            ++work->left;
            document->keepForNextLaunch(done);
        }
    }
    QTimer::singleShot(progress_delay_ms, this, [this, work] {
        Workspace* workspace = front_ != nullptr ? workspaceOf(front_) : nullptr;
        if (work->left == 0 || workspace == nullptr) {
            return;
        }
        work->tells = workspace;
        workspace->showProgress(tr("Ord keeps your unsaved text…"),
                                tr("It comes back at the next launch."), [this, work] {
                                    work->cancelled = true;
                                    cancelQuit();
                                });
    });
    done(true);
}

void Application::cancelQuit() {
    leaving_ = false;
    for (const Window& window : windows_) {
        for (int i = 0; i < window.workspace->count(); ++i) {
            window.workspace->documentAt(i)->stay();
        }
    }
    noteSession();
}

// Asks in each window about what is not kept. Stops where the user cancels.
void Application::closeNextWindow() {
    for (std::size_t i = windows_.size(); i-- > 0;) {
        QQuickWindow* window = windows_[i].window.get();
        if (window->isVisible() && !window->close()) {
            window->requestActivate();
            return;
        }
    }
}

} // namespace ord
