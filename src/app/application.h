// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "file_chooser.h"
#include "settings.h"
#include "storage.h"
#include "theme.h"
#include "workspace.h"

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

public:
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
    // Opens the documents whose unsaved text is left from a crash, in this window.
    void recover(const QQuickWindow* window);
    void quit();
    void updateTheme();

    bool eventFilter(QObject* object, QEvent* event) override;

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

    DesktopSettings& desktop_;
    Storage storage_;
    Git git_;
    Settings settings_;
    Theme theme_;
    PortalFileChooser chooser_;
    std::unique_ptr<QQmlComponent> component_;
    std::vector<Window> windows_;
    QPointer<QQuickWindow> front_; // the last one that had the keyboard
    bool quitting_ = false;
};

} // namespace ord
