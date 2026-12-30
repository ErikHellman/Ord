// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/places.h"
#include "core/recovery.h"
#include "core/session.h"
#include "file_watch.h"
#include "worker.h"

namespace ord {

// Reads and writes files on a thread of its own, one after another, so that a slow disk never
// stops the window. The destructor finishes all that waits.
class Storage {
public:
    explicit Storage(std::filesystem::path recovery_folder = RecoveryStore::default_folder())
        : recovery_(std::move(recovery_folder)),
          places_(recovery_.folder().parent_path() / "places"),
          folders_(recovery_.folder().parent_path() / "folders") {}

    void run(std::function<void()> task) { worker_.run(std::move(task)); }
    const RecoveryStore& recovery() const { return recovery_; }
    FileWatch& watch() { return watch_; }

    std::optional<Place> placeIn(const std::filesystem::path& file) { return places_.find(file); }
    void rememberPlace(const std::filesystem::path& file, Place place) {
        places_.set(file, place);
        run([this] { places_.save(); }); // does nothing if an earlier one wrote this place too
    }
    // The first use reads a file, so not on the thread of the window.
    OpenFolders& openFolders() { return folders_; }
    void rememberFolders(const std::filesystem::path& root, std::vector<std::string> open) {
        run([this, root, open = std::move(open)] {
            folders_.set(root, open);
            folders_.save();
        });
    }

private:
    RecoveryStore recovery_;
    Places places_;
    OpenFolders folders_;
    FileWatch watch_;
    Worker worker_; // the last member, because its tasks use the others
};

} // namespace ord
