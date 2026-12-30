// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "picture_viewer.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QLocale>

namespace ord {

namespace {
constexpr double zoom_step = 1.25;
} // namespace

PictureViewer::PictureViewer(std::filesystem::path file, QObject* parent)
    : Viewer(parent), file_(std::move(file)) {
    connect(&picture_, &Picture::changed, this, &PictureViewer::changed);
    connect(&picture_, &FilePicture::failed, this, &PictureViewer::failed);
    open();
}

void PictureViewer::open() {
    std::error_code error;
    stamp_ = stamp_of(file_);
    size_ = std::filesystem::file_size(file_, error);
    picture_.open(QString::fromStdString(file_.string()));
}

void PictureViewer::checkDisk() {
    const FileStamp now = stamp_of(file_);
    if (now != FileStamp{} && now != stamp_) {
        open();
    }
}

bool run_picture_command(Picture& picture, CommandId command) {
    switch (command) {
    case CommandId::ZoomIn:
        Q_EMIT picture.zoomWanted(zoom_step);
        return true;
    case CommandId::ZoomOut:
        Q_EMIT picture.zoomWanted(1 / zoom_step);
        return true;
    case CommandId::ZoomReset:
        Q_EMIT picture.zoomWanted(0);
        return true;
    case CommandId::Copy:
        if (picture.isReady()) {
            QGuiApplication::clipboard()->setImage(picture.image());
        }
        return true;
    default:
        return false;
    }
}

bool PictureViewer::run(CommandId command) {
    return run_picture_command(picture_, command) || Viewer::run(command);
}

QString PictureViewer::format() const {
    return picture_.format() == u"heif" ? QStringLiteral("HEIC") : picture_.format().toUpper();
}

QString PictureViewer::sizeText() const {
    return QLocale().formattedDataSize(static_cast<qint64>(size_), 1, QLocale::DataSizeSIFormat);
}

} // namespace ord
