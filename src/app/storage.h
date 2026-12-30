// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/recovery.h"
#include "worker.h"

namespace ord {

// Reads and writes files on a thread of its own, one after another, so that a slow disk never
// stops the window. The destructor finishes all that waits.
class Storage {
public:
    explicit Storage(std::filesystem::path recovery_folder = RecoveryStore::default_folder())
        : recovery_(std::move(recovery_folder)) {}

    void run(std::function<void()> task) { worker_.run(std::move(task)); }
    const RecoveryStore& recovery() const { return recovery_; }

private:
    RecoveryStore recovery_;
    Worker worker_; // the last member, because its tasks use the others
};

} // namespace ord
