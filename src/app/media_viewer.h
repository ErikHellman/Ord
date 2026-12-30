// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "viewer.h"

#include <QUrl>

namespace ord {

// A video or a sound. The page plays it with Qt Multimedia, which loads only then.
class MediaViewer : public Viewer {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    Q_PROPERTY(QUrl source READ source NOTIFY changed FINAL)
    Q_PROPERTY(QString format READ format CONSTANT FINAL)
    Q_PROPERTY(QString size READ size NOTIFY changed FINAL)
    // Goes up when the file is new
    Q_PROPERTY(int version READ version NOTIFY changed FINAL)

public:
    MediaViewer(std::filesystem::path file, QString format, QObject* parent = nullptr);

    QString page() const override { return QStringLiteral("MediaPage.qml"); }
    void checkDisk() override;

    QUrl source() const;
    QString format() const { return format_; }
    QString size() const;
    int version() const { return version_; }

    // Nothing here can play it, so the bytes show.
    Q_INVOKABLE void giveUp() { Q_EMIT failed({}); }

Q_SIGNALS:
    void changed();

private:
    std::filesystem::path file_;
    FileStamp stamp_;
    QString format_;
    int version_ = 0;
};

} // namespace ord
