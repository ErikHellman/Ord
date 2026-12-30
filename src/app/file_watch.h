// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QFileSystemWatcher>
#include <QObject>

#include <filesystem>
#include <map>
#include <memory>

namespace ord {

// Tells when something changes in the folders of the open files. A file itself can be replaced
// by another one at any time, so its folder is watched too. Does not work on all network disks.
class FileWatch : public QObject {
    Q_OBJECT

public:
    void add(const std::filesystem::path& file);
    void remove(const std::filesystem::path& file);

Q_SIGNALS:
    void changed(const std::filesystem::path& folder);

private:
    void watchFiles(const std::filesystem::path& folder);

    std::unique_ptr<QFileSystemWatcher> watcher_; // made for the first file
    std::map<std::filesystem::path, int> files_;  // how many documents have it
};

} // namespace ord
