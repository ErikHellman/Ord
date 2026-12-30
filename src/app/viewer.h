// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "commands.h"
#include "core/file.h"
#include "core/places.h"
#include "picker.h"

#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

#include <expected>
#include <filesystem>
#include <functional>
#include <optional>

namespace ord {

// Shows a file in place of the editor. Only a save changes the file.
class Viewer : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    // The QML file that shows it
    Q_PROPERTY(QString page READ page CONSTANT FINAL)

public:
    using QObject::QObject;

    virtual QString page() const = 0;
    // For the switch between this and the bytes. Empty if there is none.
    virtual QString switchName() const { return {}; }
    // True if the command has no other meaning for this file. Those that change a text never have
    // one.
    virtual bool run(CommandId command);
    // Reads or changes a text in the editor
    static bool isForText(CommandId command);
    virtual Picker::LineAnswer goToLine(QStringView /*text*/) { return {}; }

    // Brings back the place that shows now, after goToLine().
    virtual std::function<void()> placeKeeper() { return {}; }

    // For the next time that this file opens. Only the viewer knows what the numbers mean.
    virtual std::optional<Place> placeToKeep() const { return std::nullopt; }
    virtual void returnTo(const Place& /*place*/) {}

    virtual bool isModified() const { return false; }
    // Writes the content as it is now, on any thread.
    using Saver = std::function<std::expected<FileStamp, SaveError>(
        const std::filesystem::path& file, const std::optional<FileStamp>& expected)>;
    virtual Saver saver() { return {}; }
    virtual void saved(const std::filesystem::path& /*file*/) {}
    // Of the file that the changes belong to
    virtual std::optional<FileStamp> stamp() const { return std::nullopt; }
    // Makes the content with the changes, on any thread, for a copy that survives a crash. Empty
    // if there can be none.
    virtual std::function<std::string()> keeper() const { return {}; }
    // The bytes that such a copy has, about
    virtual std::uintmax_t keptSize() const { return 0; }
    // Reads the file again. The changes are gone.
    virtual void revert() {}
    // Another program can have changed the file.
    virtual void checkDisk() {}

Q_SIGNALS:
    void modifiedChanged();
    void focusWanted(); // the keyboard goes to the page
    // It cannot show this file, so its bytes show. The reason can be empty.
    void failed(const QString& reason);
    // Shows these bytes of the file.
    void bytesWanted(quint64 offset, quint64 count);
};

} // namespace ord
