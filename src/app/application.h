// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "file_chooser.h"
#include "settings.h"
#include "storage.h"
#include "theme.h"
#include "workspace.h"

#include <QObject>
#include <QQmlComponent>

#include <memory>
#include <vector>

class QQmlEngine;
class QQuickWindow;

namespace ord {

class DesktopSettings;
class EditorView;

// All windows of the program.
class Application : public QObject {
    Q_OBJECT

public:
    explicit Application(DesktopSettings& desktop);
    ~Application() override;

    // Loads the window from QML. Takes some milliseconds.
    void load(QQmlEngine& engine);
    // A window with this first document. Null if the QML has an error.
    QQuickWindow* openWindow(std::unique_ptr<Document> first);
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
    Workspace* workspaceOf(const QObject* window) const;
    void closed(QQuickWindow* window);

    DesktopSettings& desktop_;
    Storage storage_;
    Settings settings_;
    Theme theme_;
    PortalFileChooser chooser_;
    std::unique_ptr<QQmlComponent> component_;
    std::vector<Window> windows_;
    bool quitting_ = false;
};

} // namespace ord
