// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "file_watch.h"

#include <algorithm>

namespace ord {
namespace {

QString name_of(const std::filesystem::path& path) {
    return QString::fromStdString(path.string());
}

} // namespace

void FileWatch::add(const std::filesystem::path& file) {
    if (file.empty() || ++files_[file] > 1) {
        return;
    }
    if (watcher_ == nullptr) {
        watcher_ = std::make_unique<QFileSystemWatcher>();
        connect(watcher_.get(), &QFileSystemWatcher::directoryChanged, this,
                [this](const QString& name) {
                    const std::filesystem::path folder = name.toStdString();
                    watchFiles(folder); // one that was replaced is not watched any more
                    Q_EMIT changed(folder);
                });
        connect(watcher_.get(), &QFileSystemWatcher::fileChanged, this,
                [this](const QString& name) {
                    const std::filesystem::path folder =
                        std::filesystem::path(name.toStdString()).parent_path();
                    watchFiles(folder);
                    Q_EMIT changed(folder);
                });
    }
    // Without the folder, which may not exist yet, activating the window finds the changes.
    std::error_code error;
    if (std::filesystem::exists(file.parent_path(), error)) {
        watcher_->addPath(name_of(file.parent_path()));
        watchFiles(file.parent_path());
    }
}

void FileWatch::watchFiles(const std::filesystem::path& folder) {
    const QStringList watched = watcher_->files();
    for (const auto& [file, count] : files_) {
        std::error_code error;
        if (file.parent_path() == folder && !watched.contains(name_of(file)) &&
            std::filesystem::exists(file, error)) {
            watcher_->addPath(name_of(file));
        }
    }
}

void FileWatch::remove(const std::filesystem::path& file) {
    const auto found = files_.find(file);
    if (found == files_.end() || --found->second > 0) {
        return;
    }
    files_.erase(found);
    watcher_->removePath(name_of(file));
    const std::filesystem::path folder = file.parent_path();
    if (std::ranges::none_of(
            files_, [&](const auto& other) { return other.first.parent_path() == folder; })) {
        watcher_->removePath(name_of(folder));
    }
}

} // namespace ord
