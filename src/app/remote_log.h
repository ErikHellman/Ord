// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "remotes.h"

#include <QObject>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <filesystem>
#include <memory>

namespace ord {

// A file of a host that Ord follows: its end, or all of it, in a copy without a name on this
// computer. The copy is gone with this object, also after a crash.
class RemoteLog : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    // "Last 10 MB of 3.7 GB", or how much of the whole file is here
    Q_PROPERTY(QString part READ part NOTIFY changed FINAL)
    // "Following" or "Connection lost"
    Q_PROPERTY(QString state READ state NOTIFY changed FINAL)
    Q_PROPERTY(bool lost READ isLost NOTIFY changed FINAL)
    // What the button does: Load Whole File, Cancel, Try Again, or nothing
    Q_PROPERTY(QString action READ action NOTIFY changed FINAL)

public:
    RemoteLog(Remotes& remotes, RemotePlace place, bool sudo, QObject* parent);
    ~RemoteLog() override;

    // Of the copy that shows. Works as long as this object lives.
    std::filesystem::path copy() const;
    QString part() const;
    QString state() const;
    bool isLost() const { return !problem_.isEmpty(); }
    bool isCut() const { return shown_.state.cut; }
    QString action() const;
    Q_INVOKABLE void act();

Q_SIGNALS:
    void changed();
    void ready();                       // The first part is here.
    void failed(const QString& reason); // before that
    void grew();
    // The copy is a new file, in which the text of the old one begins at this place.
    void replaced(quint64 begin);
    void told(const QString& message);

private:
    struct Copy {
        int descriptor = -1;
        std::shared_ptr<RemoteTail> tail;
        RemoteTail::State state;
        std::uint64_t begin = 0; // of the copy, in the file of the host
    };
    static Copy make(const RemotePlace& place, bool sudo, bool whole, QString& problem);
    static void drop(Copy& copy);
    void step();
    void stepWhole();

    Remotes& remotes_;
    RemotePlace place_;
    bool sudo_;
    Copy shown_;
    Copy whole_; // while it loads
    bool ready_ = false;
    bool running_ = false;
    QString problem_;
    QTimer timer_;
};

} // namespace ord
