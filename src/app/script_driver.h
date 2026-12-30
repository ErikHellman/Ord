// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QObject>
#include <QStringList>

class QQuickWindow;

namespace ord {

// Uses the window like a person, for tests of the whole program. Active only when ORD_SCRIPT
// names a file with one step in each line:
//
//   key ctrl+shift+s      presses and releases a key
//   text some words       types
//   click 100 20 [right|middle|double]
//   move 100 20           moves the pointer; drag 10 10 200 10 also holds the button
//   wait 200              milliseconds. Each step also waits for the event loop.
//   shot /tmp/a.png       saves a picture of the window
//   print                 writes the state as JSON to stdout
//   # a comment
class ScriptDriver : public QObject {
    Q_OBJECT

public:
    static ScriptDriver* create(QObject* parent);

private:
    ScriptDriver(const QStringList& steps, QObject* parent);
    void next();
    int run(const QString& step); // the time to wait after it
    static QQuickWindow* window();

    QStringList steps_;
};

} // namespace ord
