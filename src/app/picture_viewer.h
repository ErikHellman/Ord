// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/file.h"
#include "picture.h"
#include "viewer.h"

namespace ord {

// Zoom and copy. False for all others.
bool run_picture_command(Picture& picture, CommandId command);

// A file that is a picture
class PictureViewer : public Viewer {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    Q_PROPERTY(ord::Picture* picture READ picture CONSTANT FINAL)
    // "PNG"
    Q_PROPERTY(QString format READ format NOTIFY changed FINAL)
    Q_PROPERTY(QString size READ sizeText NOTIFY changed FINAL)

public:
    explicit PictureViewer(std::filesystem::path file, QObject* parent = nullptr);

    QString page() const override { return QStringLiteral("PicturePage.qml"); }
    bool run(CommandId command) override;
    void checkDisk() override;

    Picture* picture() { return &picture_; }
    QString format() const;
    QString sizeText() const;

Q_SIGNALS:
    void changed();
    void failed(const QString& reason);

private:
    void open();

    std::filesystem::path file_;
    FileStamp stamp_;
    std::uint64_t size_ = 0;
    FilePicture picture_;
};

} // namespace ord
