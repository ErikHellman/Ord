// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "application.h"

#include "count_use.h"
#include "desktop_settings.h"
#include "editor_view.h"
#include "window_frame.h"

#include "core/piped_input.h"

#include <QCoreApplication>
#include <QFont>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QUrl>

#include <algorithm>

namespace ord {

using namespace Qt::StringLiterals;

Application::Application(DesktopSettings& desktop)
    : desktop_(desktop), settings_(Settings::userFile()), telemetry_(settings_, Telemetry::setup()),
      theme_(desktop.isDark()) {
    connect(&desktop_, &DesktopSettings::changed, this, &Application::updateTheme);
    connect(&settings_, &Settings::changed, this, &Application::updateTheme);
    storage_.whenRemote([this](Remotes& remotes) {
        connect(&remotes, &Remotes::asked, this, [this](const auto& question) {
            Workspace* front = workspaceOf(front_);
            if (front == nullptr && !windows_.empty()) {
                front = windows_.back().workspace.get();
            }
            front != nullptr ? front->askRemote(question) : question->answer(std::nullopt);
        });
    });
}

Application::~Application() = default;

void Application::load(QQmlEngine& engine) {
    component_ = std::make_unique<QQmlComponent>(&engine);
    component_->loadUrl(QUrl(u"qrc:/qt/qml/Ord/qml/Main.qml"_s), QQmlComponent::Asynchronous);
}

void Application::loadFonts() const {
    QFont text(settings_.fontFamily());
    text.setPixelSize(static_cast<int>(settings_.fontSize()));
    QFont interface(Theme::font());
    interface.setPixelSize(13);
    interface.setWeight(QFont::Bold);
    QFont weaker = interface;
    weaker.setPixelSize(12);
    weaker.setWeight(QFont::DemiBold);
    for (const QFont& font : {text, interface, weaker}) {
        std::ignore = QFontMetricsF(font).ascent();
    }
}

void Application::waitUntilLoaded() const {
    while (!component_->isReady() && !component_->isError()) {
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents |
                                        QEventLoop::WaitForMoreEvents);
    }
}

void Application::updateTheme() {
    const Settings::Appearance appearance = settings_.appearance();
    theme_.setName(settings_.theme());
    theme_.setDark(appearance == Settings::Appearance::System
                       ? desktop_.isDark()
                       : appearance == Settings::Appearance::Dark);
    theme_.setHighContrast(desktop_.highContrast());
    using Wanted = Settings::Motion;
    const Wanted motion = settings_.motion();
    theme_.setMotion(motion == Wanted::Off ? Motion::None
                     : motion == Wanted::Reduced ||
                             (motion == Wanted::System && desktop_.reducedMotion())
                         ? Motion::Fades
                         : Motion::Full);
}

QQuickWindow* Application::openWindow(std::unique_ptr<Document> first,
                                      const std::filesystem::path& folder) {
    QQuickWindow* window = openWindow(Session::Window{.folder = folder}, std::move(first));
    if (window != nullptr && is_remote(folder)) { // The user asked for it.
        windows_.back().workspace->folder()->connectNow();
    }
    return window;
}

QQuickWindow* Application::openWindow(const Session::Window& wanted,
                                      std::unique_ptr<Document> front) {
    updateTheme();
    WindowFrame::setSystemTitleBar(settings_.systemTitleBar());
    auto workspace = std::make_unique<Workspace>(
        Services{.storage = storage_, .settings = settings_, .chooser = chooser_, .git = git_});
    const bool given = front != nullptr;
    workspace->restore(wanted, std::move(front));
    if (!given && !wanted.tabs.empty() && !wanted.tabs[wanted.current].copy.empty()) {
        windows_.push_back({.workspace = std::move(workspace), .window = nullptr});
        recoverTab(wanted.tabs[wanted.current].copy); // before the first frame
        workspace = std::move(windows_.back().workspace);
        windows_.pop_back();
    }
    if (!wanted.folder.empty()) {
        workspace->setFolder(wanted.folder, false);
    }

    std::unique_ptr<QObject> root(component_->createWithInitialProperties(
        {{u"desktop"_s, QVariant::fromValue(&desktop_)},
         {u"workspace"_s, QVariant::fromValue(workspace.get())}}));
    auto* window = qobject_cast<QQuickWindow*>(root.get());
    if (window == nullptr) {
        qCritical("%s", qPrintable(component_->errorString()));
        return nullptr;
    }
    std::ignore = root.release();
    // Frames are paced by the frame callbacks of the compositor. A queue in the driver on
    // top of that only adds latency, and stalls in some compositors.
    QSurfaceFormat format = window->requestedFormat();
    format.setSwapInterval(0);
    window->setFormat(format);

    if (wanted.width > 0 && wanted.height > 0) {
        window->resize(wanted.width, wanted.height);
    }
    window->installEventFilter(this);
    workspace->setWindow(window);
    workspace->setEditor(editorOf(window));
    connect(workspace.get(), &Workspace::closeWindow, window, &QWindow::close);
    connect(workspace.get(), &Workspace::closeCancelled, this, [this] {
        if (leaving_) {
            cancelQuit();
        }
    });
    connect(workspace.get(), &Workspace::sessionChanged, this, &Application::noteSession);
    connect(workspace.get(), &Workspace::quitWanted, this, &Application::quit);
    connect(workspace.get(), &Workspace::settingsWanted, this, &Application::showSettings);
    connect(workspace.get(), &Workspace::privacyWanted, this, &Application::showPrivacy);
    connect(workspace.get(), &Workspace::helpWanted, this, &Application::showHelp);
    connect(workspace.get(), &Workspace::newWindowWanted, this,
            [this] { newWindow(documentOf({})); });
    connect(workspace.get(), &Workspace::moveToNewWindow, this,
            [this, from = workspace.get()](int index) { moveToNewWindow(from, index); });
    connect(workspace.get(), &Workspace::folderWanted, this,
            [this, from = workspace.get()](const std::filesystem::path& path) {
                openFolder(path, from);
            });
    connect(workspace.get(), &Workspace::fileInNewWindowWanted, this,
            &Application::openFileInNewWindow);
    connect(workspace.get(), &Workspace::fileRenamed, this,
            [this](const std::filesystem::path& from, const std::filesystem::path& to) {
                for (const Window& each : windows_) {
                    each.workspace->followRename(from, to);
                }
            });
    connect(workspace.get(), &Workspace::mergeWanted, this,
            [this, into = workspace.get()] { mergeWindows(into); });
    connect(workspace.get(), &Workspace::emptied, window, &QWindow::close, Qt::QueuedConnection);
    windows_.push_back(
        {.workspace = std::move(workspace), .window = std::unique_ptr<QQuickWindow>(window)});
    return window;
}

QQuickWindow* Application::newWindow(std::unique_ptr<Document> first,
                                     const std::filesystem::path& folder) {
    QQuickWindow* window = openWindow(std::move(first), folder);
    if (window != nullptr) {
        window->show();
        front_ = window;
    }
    return window;
}

// The window that has this folder comes to the front. An unused window without a folder takes it.
void Application::openFolder(const std::filesystem::path& folder, Workspace* from) {
    std::error_code error;
    const auto place = remote_place(folder);
    std::filesystem::path root =
        place ? place->file() : std::filesystem::absolute(folder, error).lexically_normal();
    if (!root.has_filename() && root != root.root_path()) {
        root = root.parent_path(); // "/a/b/"
    }
    for (const Window& window : windows_) {
        const FolderModel* open = window.workspace->folder();
        if (open != nullptr && open->root() == root) {
            window.window->raise();
            window.window->requestActivate();
            front_ = window.window.get();
            return;
        }
    }
    if (!place) {
        count_use("folder_open");
    }
    if (from != nullptr && from->folder() == nullptr && from->count() == 1 &&
        from->document()->unused()) {
        from->setFolder(root);
        return;
    }
    newWindow(documentOf({}), root);
}

void Application::openFileInNewWindow(const std::filesystem::path& file) {
    for (const Window& window : windows_) {
        if (const int tab = window.workspace->find(file); tab >= 0) {
            if (window.workspace->count() > 1 || window.workspace->folder() != nullptr) {
                if (window.workspace->count() == 1) {
                    window.workspace->newTab(); // the folder keeps its window
                }
                Workspace* from = window.workspace.get(); // the list of windows changes
                if (const QQuickWindow* added = newWindow(documentOf({}))) {
                    workspaceOf(added)->add(from->take(from->find(file)));
                }
            }
            return;
        }
    }
    if (const QQuickWindow* window = newWindow(documentOf({}))) {
        workspaceOf(window)->openFile(file);
    }
}

void Application::moveToNewWindow(Workspace* from, int index) {
    if (from->count() < 2) {
        return; // it has a window of its own
    }
    if (const QQuickWindow* window = newWindow(documentOf({}))) {
        workspaceOf(window)->add(from->take(index));
    }
}

void Application::mergeWindows(Workspace* into) {
    for (const Window& other : windows_) {
        while (other.workspace.get() != into && other.workspace->count() > 0) {
            into->add(other.workspace->take(0));
        }
    }
}

std::unique_ptr<Document> Application::documentOf(const std::string& bytes) {
    auto document = std::make_unique<Document>(&storage_);
    const std::shared_ptr<char> copy(new char[bytes.size()], std::default_delete<char[]>());
    std::ranges::copy(bytes, copy.get());
    document->create(decode_text(copy, bytes.size()).text);
    return document;
}

void Application::open(const OpenRequest& request,
                       const std::shared_ptr<const void>& until_closed) {
    const bool empty = request.targets.empty() && !request.text && request.stream.empty();
    QQuickWindow* window = front_;
    if (window == nullptr && !windows_.empty()) {
        window = windows_.back().window.get();
    }
    // The first folder gets the files, in a window of its own.
    std::error_code error;
    const auto folder = std::ranges::find_if(request.targets, [&](const Target& target) {
        return !is_remote(target.file) && std::filesystem::is_directory(target.file, error);
    });
    if (folder != request.targets.end()) {
        openFolder(folder->file, window != nullptr ? workspaceOf(window) : nullptr);
        window = front_;
    } else if (window == nullptr || request.new_window || empty) {
        window = newWindow(documentOf({}));
    }
    if (window == nullptr) {
        return;
    }
    openRest(window, request, until_closed);
    if (empty && until_closed != nullptr) {
        workspaceOf(window)->document()->keep(until_closed);
    }
    if (!request.activation_token.empty()) {
        // Qt reads it in requestActivate().
        qputenv("XDG_ACTIVATION_TOKEN", QByteArray::fromStdString(request.activation_token));
    }
    window->raise();
    window->requestActivate();
}

void Application::openRest(QQuickWindow* window, const OpenRequest& request,
                           const std::shared_ptr<const void>& until_closed) {
    Workspace* workspace = workspaceOf(window);
    workspace->open(request.targets, until_closed);
    if (!request.stream.empty() && is_stream_file(request.stream)) {
        Document* document = workspace->follow(request.stream);
        if (until_closed != nullptr) {
            document->keep(until_closed);
        }
    }
    if (request.text) {
        const Document* now = workspace->document();
        const int unused = now != nullptr && now->loaded() && now->file().empty() &&
                                   now->viewer() == nullptr && now->text().empty() &&
                                   !now->modified()
                               ? workspace->current()
                               : -1;
        Document* document = workspace->add(documentOf(*request.text));
        if (until_closed != nullptr) {
            document->keep(until_closed);
        }
        if (unused >= 0) {
            workspace->close(unused);
        }
    }
}

EditorView* Application::editorOf(const QQuickWindow* window) {
    return window->property("editor").value<EditorView*>();
}

Workspace* Application::workspaceOf(const QObject* window) const {
    const auto found = std::ranges::find_if(
        windows_, [window](const Window& entry) { return entry.window.get() == window; });
    return found != windows_.end() ? found->workspace.get() : nullptr;
}

bool Application::recoverTab(const std::string& id) {
    for (const Window& window : windows_) {
        if (window.workspace->waitsFor(id)) {
            const auto copy = storage_.recovery().read(id);
            const auto own_id = copy ? storage_.recovery().adopt(id) : std::nullopt;
            return own_id && window.workspace->recoverTab(id, *own_id, *copy);
        }
    }
    return false;
}

void Application::recover(const QQuickWindow* window) {
    Workspace* workspace = workspaceOf(window);
    const std::vector<std::string> ids = storage_.recovery().abandoned();
    const int shown = workspace->current();
    const bool has_file =
        workspace->document() != nullptr && !workspace->document()->file().empty();
    for (const std::string& id : ids) {
        if (recoverTab(id)) {
            continue;
        }
        const auto copy = storage_.recovery().read(id);
        const auto own_id = copy ? storage_.recovery().adopt(id) : std::nullopt;
        const int same = copy && !copy->file.empty() ? workspace->find(copy->file) : -1;
        if (own_id && same >= 0 && !workspace->documentAt(same)->modified()) {
            workspace->documentAt(same)->recover(*own_id, *copy);
        } else if (own_id) {
            auto document = std::make_unique<Document>(&storage_);
            document->recover(*own_id, *copy);
            workspace->add(std::move(document));
        }
    }
    if (has_file) { // the file that the user asked for stays in front
        workspace->select(shown);
    }
}

void Application::closed(QQuickWindow* window) {
    // Later, because the window is in the middle of an event.
    QMetaObject::invokeMethod(
        this,
        [this, window] {
            std::erase_if(windows_,
                          [window](const Window& entry) { return entry.window.get() == window; });
            if (windows_.empty()) {
                if (!leaving_) { // the user closed the last tab
                    writeSession();
                }
                QCoreApplication::quit();
            } else if (leaving_) {
                closeNextWindow();
            } else {
                noteSession();
            }
        },
        Qt::QueuedConnection);
}

// Its code loads at the first use. A window that closes is gone, with its memory.
QQuickWindow* Application::makeWindow(const QString& file, std::unique_ptr<QQuickWindow>& window) {
    if (window == nullptr) {
        QQmlComponent component(component_->engine(), QUrl(u"qrc:/qt/qml/Ord/qml/"_s + file));
        std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{u"desktop"_s, QVariant::fromValue(&desktop_)},
                                                   {u"program"_s, QVariant::fromValue(this)}}));
        auto* made = qobject_cast<QQuickWindow*>(root.get());
        if (made == nullptr) {
            qCritical("%s", qPrintable(component.errorString()));
            return nullptr;
        }
        std::ignore = root.release();
        window.reset(made);
        connect(made, &QWindow::visibleChanged, this, [&window](bool visible) {
            if (!visible) {
                window.release()->deleteLater();
            }
        });
    }
    window->show();
    window->raise();
    window->requestActivate();
    return window.get();
}

void Application::settingsPageShown(int page) {
    if (page == 1) {
        count_use("screen_view", {{"screen", "Settings Shortcuts"}});
    }
}

void Application::showSettings() {
    if (settings_window_ == nullptr) {
        count_use("screen_view", {{"screen", "Settings"}});
    }
    makeWindow(u"SettingsWindow.qml"_s, settings_window_);
}

void Application::showPrivacy() {
    showSettings();
    if (settings_window_ != nullptr) {
        QMetaObject::invokeMethod(settings_window_.get(), "showPrivacy");
    }
}

void Application::showHelp(const QString& article) {
    if (help_ == nullptr) {
        help_ = std::make_unique<Help>(settings_);
        // In the window that had the keyboard last
        connect(help_.get(), &Help::commandWanted, this, [this](CommandId id) {
            Workspace* const workspace = workspaceOf(front_);
            const auto command = std::ranges::find(commands(), id, &Command::id);
            count_use("help_command", {{"command", command->name}, {"ran", workspace != nullptr}});
            if (workspace != nullptr) {
                front_->requestActivate();
                workspace->run(id);
            }
        });
    }
    help_->open(article);
    if (help_window_ != nullptr) {
        makeWindow(u"HelpWindow.qml"_s, help_window_);
        return;
    }
    count_use("screen_view", {{"screen", "Help"}});
    if (const QQuickWindow* const window = makeWindow(u"HelpWindow.qml"_s, help_window_)) {
        connect(window, &QObject::destroyed, help_.get(), &Help::endSearch);
    }
}

bool Application::eventFilter(QObject* object, QEvent* event) {
    Workspace* workspace = workspaceOf(object);
    if (workspace == nullptr) {
        return false;
    }
    switch (event->type()) {
    case QEvent::KeyPress:
        return workspace->handleKey(static_cast<const QKeyEvent&>(*event));
    case QEvent::FocusIn:
        front_ = static_cast<QQuickWindow*>(object);
        workspace->checkDisk();
        git_.refresh();
        break;
    case QEvent::Resize:
        noteSession();
        break;
    case QEvent::Close:
        if (windows_.size() == 1 && !leaving_ && !workspace->mayClose()) {
            event->ignore();
            quit(); // comes back here
            return true;
        }
        if (!workspace->requestClose()) {
            event->ignore();
            return true;
        }
        closed(static_cast<QQuickWindow*>(object));
        break;
    default:
        break;
    }
    return false;
}

} // namespace ord
