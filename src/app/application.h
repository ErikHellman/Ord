// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "file_chooser.h"
#include "help.h"
#include "settings.h"
#include "storage.h"
#include "telemetry.h"
#include "theme.h"
#include "workspace.h"

#include <QBasicTimer>
#include <QObject>
#include <QPointer>
#include <QQmlComponent>
#include <QQuickWindow>

#include <memory>
#include <vector>

class QQmlEngine;

namespace ord {

class DesktopSettings;
class EditorView;

// All windows of the program.
class Application : public QObject {
    Q_OBJECT
    Q_PROPERTY(ord::Help* help READ help CONSTANT FINAL)

public:
    Help* help() const { return help_.get(); }
    explicit Application(DesktopSettings& desktop);
    ~Application() override;

    // Loads the window from QML on the thread of the engine, which takes some milliseconds.
    void load(QQmlEngine& engine);
    // Loads the fonts of the first frame on this thread, which has nothing else to do then.
    void loadFonts() const;
    void waitUntilLoaded() const;
    // A window with this first document. Null if the QML has an error.
    QQuickWindow* openWindow(std::unique_ptr<Document> first,
                             const std::filesystem::path& folder = {});
    // The same with the tabs of the last time. Without a document the tab that was in front shows.
    QQuickWindow* openWindow(const Session::Window& window, std::unique_ptr<Document> front);

    // If this program reads and writes the session. Only one of all that run can do so.
    void keepSession(bool keeps) { keeps_session_ = keeps; }
    // The windows that a launch with this request opens. The last one is in front, and is there
    // also without a session.
    Session startSession(const OpenRequest& request);
    // The other windows, and all unsaved texts, after the first frame.
    void restoreRest(const Session& session, QQuickWindow* front);
    // Opens what a command asks for, in the front window or a new one. The caller waits until
    // the tabs are closed.
    void open(const OpenRequest& request, const std::shared_ptr<const void>& until_closed);
    // The rest of a request, whose first document is in this window already.
    void openRest(QQuickWindow* window, const OpenRequest& request,
                  const std::shared_ptr<const void>& until_closed);
    // A document with the text of another program, in any encoding
    std::unique_ptr<Document> documentOf(const std::string& bytes);
    static EditorView* editorOf(const QQuickWindow* window);

    Storage& storage() { return storage_; }
    Telemetry& telemetry() { return telemetry_; }
    Q_INVOKABLE void quit();
    // For the counts. The first page counts with the window.
    Q_INVOKABLE void settingsPageShown(int page);
    void showSettings();
    Q_INVOKABLE void showHelp(const QString& article);
    void showPrivacy(); // the switches in the settings
    // Of the component, with the program and the desktop. It is gone when it closes.
    QQuickWindow* makeWindow(const QString& file, std::unique_ptr<QQuickWindow>& window);
    // The system ends the program, so there is no time for questions.
    void quitAtOnce();
    void updateTheme();

    bool eventFilter(QObject* object, QEvent* event) override;

protected:
    void timerEvent(QTimerEvent* event) override;

private:
    struct Window {
        std::unique_ptr<Workspace> workspace; // after the window, which uses it
        std::unique_ptr<QQuickWindow> window;
    };
    QQuickWindow* newWindow(std::unique_ptr<Document> first,
                            const std::filesystem::path& folder = {});
    void openFolder(const std::filesystem::path& folder, Workspace* from);
    void openFileInNewWindow(const std::filesystem::path& file);
    void moveToNewWindow(Workspace* from, int index);
    void mergeWindows(Workspace* into);
    Workspace* workspaceOf(const QObject* window) const;
    void closed(QQuickWindow* window);
    // Opens the documents whose unsaved text is left from a crash, in this window, and gives the
    // tabs of the session their text.
    void recover(const QQuickWindow* window);
    bool recoverTab(const std::string& id);
    Session sessionNow() const;
    void noteSession(); // writes it soon
    void writeSession();
    void keepTexts(const std::function<void(bool all)>& then);
    void closeNextWindow();
    void cancelQuit();

    DesktopSettings& desktop_;
    Storage storage_;
    Git git_;
    Settings settings_;
    Telemetry telemetry_;
    Theme theme_;
    PortalFileChooser chooser_;
    std::unique_ptr<QQmlComponent> component_;
    std::vector<Window> windows_;
    std::unique_ptr<QQuickWindow> settings_window_;
    std::unique_ptr<QQuickWindow> help_window_;
    std::unique_ptr<Help> help_;
    QPointer<QQuickWindow> front_; // the last one that had the keyboard
    bool leaving_ = false;
    bool keeps_session_ = false;
    bool records_session_ = false; // after all of the last one is here
    QBasicTimer session_timer_;
};

} // namespace ord
