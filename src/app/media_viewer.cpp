// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "media_viewer.h"

#include <QLocale>

#include <algorithm>
#include <utility>

namespace ord {

namespace {

constexpr double zoom_step = 1.25;
constexpr double largest = 16;

} // namespace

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

bool MediaViewer::run(CommandId command) {
    if (picture_.isEmpty()) {
        return Viewer::run(command);
    }
    switch (command) {
    case CommandId::ZoomIn:
        zoomAt({}, zoom_step);
        return true;
    case CommandId::ZoomOut:
        zoomAt({}, 1 / zoom_step);
        return true;
    case CommandId::ZoomReset:
        fit();
        return true;
    default:
        return Viewer::run(command);
    }
}

void MediaViewer::setRoom(QSizeF page, QSizeF picture) {
    page_ = page;
    picture_ = picture;
    place(offset_);
}

void MediaViewer::zoomAt(QPointF point, double factor) {
    if (picture_.isEmpty()) {
        return;
    }
    const double before = zoom_;
    zoom_ = std::clamp(zoom_ * factor, 1.0, largest);
    place(point - ((point - offset_) * (zoom_ / before)));
}

void MediaViewer::moveBy(QPointF distance) {
    place(offset_ + distance);
}

void MediaViewer::fit() {
    zoom_ = 1;
    place({});
}

// A picture that is larger than the page has no empty edge. A smaller one is in the middle.
void MediaViewer::place(QPointF offset) {
    const double x = std::max(0.0, ((picture_.width() * zoom_) - page_.width()) / 2);
    const double y = std::max(0.0, ((picture_.height() * zoom_) - page_.height()) / 2);
    offset_ = {std::clamp(offset.x(), -x, x), std::clamp(offset.y(), -y, y)};
    Q_EMIT moved();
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
