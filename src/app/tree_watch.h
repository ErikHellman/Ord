// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "worker.h"

#include <QObject>
#include <QSocketNotifier>

#include <filesystem>
#include <memory>
#include <set>
#include <stop_token>

namespace ord {

// Tells when a file changes in a folder or the folders in it, without those that hold the work
// of tools. Uses one watch of the system for each folder.
class TreeWatch : public QObject {
    Q_OBJECT

public:
    static constexpr std::size_t most_folders = 8'000;

    explicit TreeWatch(QObject* parent = nullptr);
    ~TreeWatch() override;

    void addTree(const std::filesystem::path& root);
    // Only this folder
    void addFolder(const std::filesystem::path& folder);

Q_SIGNALS:
    void changed();

private:
    void read();

    int descriptor_ = -1;
    std::unique_ptr<QSocketNotifier> notifier_;
    std::stop_source stop_;
    // Used by the worker, and by read() with the mutex
    struct State;
    std::unique_ptr<State> state_;
    Worker worker_;
};

} // namespace ord
