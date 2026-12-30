// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QStringList>

#include <functional>

class QWindow;

namespace ord {

// Asks for files with the dialog of the desktop.
class FileChooser {
public:
    enum class Answer : std::uint8_t { Chosen, Cancelled, NoDialog };
    using Then = std::function<void(Answer answer, const QStringList& paths)>;

    FileChooser() = default;
    virtual ~FileChooser() = default;
    FileChooser(const FileChooser&) = delete;
    FileChooser& operator=(const FileChooser&) = delete;

    // `folder` can be empty. `then` runs later, from the event loop.
    virtual void open(QWindow* parent, const QString& folder, Then then) = 0;
    virtual void openFolder(QWindow* parent, const QString& folder, Then then) = 0;
    virtual void save(QWindow* parent, const QString& folder, const QString& name, Then then) = 0;
};

// The file chooser portal, so each desktop shows its own dialog.
class PortalFileChooser : public FileChooser {
public:
    void open(QWindow* parent, const QString& folder, Then then) override;
    void openFolder(QWindow* parent, const QString& folder, Then then) override;
    void save(QWindow* parent, const QString& folder, const QString& name, Then then) override;
};

} // namespace ord
