// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "media_viewer.h"

#include <QLocale>

#include <utility>

namespace ord {

MediaViewer::MediaViewer(std::filesystem::path file, QString format, QObject* parent)
    : Viewer(parent), file_(std::move(file)), stamp_(stamp_of(file_)), format_(std::move(format)) {}

QUrl MediaViewer::source() const {
    return QUrl::fromLocalFile(QString::fromStdString(file_.string()));
}

QString MediaViewer::size() const {
    std::error_code error;
    const auto bytes = std::filesystem::file_size(file_, error);
    return error ? QString()
                 : QLocale().formattedDataSize(static_cast<qint64>(bytes), 1,
                                               QLocale::DataSizeSIFormat);
}

void MediaViewer::checkDisk() {
    const FileStamp now = stamp_of(file_);
    if (now != FileStamp{} && now != stamp_) {
        stamp_ = now;
        ++version_;
        Q_EMIT changed();
    }
}

} // namespace ord
