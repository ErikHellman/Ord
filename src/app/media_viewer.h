// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "viewer.h"

#include <QPointF>
#include <QSizeF>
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
    // Of the picture of a video. 1 is as large as the page has room for.
    Q_PROPERTY(double zoom READ zoom NOTIFY moved FINAL)
    // The middle of the picture, from the middle of the page
    Q_PROPERTY(QPointF offset READ offset NOTIFY moved FINAL)

public:
    MediaViewer(std::filesystem::path file, QString format, QObject* parent = nullptr);

    QString page() const override { return QStringLiteral("MediaPage.qml"); }
    bool run(CommandId command) override;
    void checkDisk() override;

    QUrl source() const;
    QString format() const { return format_; }
    QString size() const;
    int version() const { return version_; }

    double zoom() const { return zoom_; }
    QPointF offset() const { return offset_; }
    // The size of the page, and of the picture in it without zoom. Empty for a sound.
    Q_INVOKABLE void setRoom(QSizeF page, QSizeF picture);
    // The point stays where it is. It counts from the middle of the page.
    Q_INVOKABLE void zoomAt(QPointF point, double factor);
    Q_INVOKABLE void moveBy(QPointF distance);
    Q_INVOKABLE void fit();

    // Nothing here can play it, so the bytes show.
    Q_INVOKABLE void giveUp() { Q_EMIT failed({}); }

Q_SIGNALS:
    void changed();
    void moved();

private:
    void place(QPointF offset);

    std::filesystem::path file_;
    FileStamp stamp_;
    QString format_;
    int version_ = 0;
    double zoom_ = 1;
    QPointF offset_;
    QSizeF page_;
    QSizeF picture_;
};

} // namespace ord
