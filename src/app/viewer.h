// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "commands.h"
#include "picker.h"

#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

namespace ord {

// Shows a file in place of the editor. It never changes the file.
class Viewer : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    // The QML file that shows it
    Q_PROPERTY(QString page READ page CONSTANT FINAL)

public:
    using QObject::QObject;

    virtual QString page() const = 0;
    // True if the command has no other meaning for this file. Those that change a text never have
    // one.
    virtual bool run(CommandId command);
    virtual Picker::LineAnswer goToLine(QStringView /*text*/) { return {}; }

Q_SIGNALS:
    void focusWanted(); // the keyboard goes to the page
};

} // namespace ord
