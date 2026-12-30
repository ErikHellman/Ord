// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/recovery.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace ord {

// Reads and writes files on a thread of its own, one after another, so that a slow disk never
// stops the window. The destructor finishes all that waits.
class Storage {
public:
    explicit Storage(std::filesystem::path recovery_folder = RecoveryStore::default_folder())
        : recovery_(std::move(recovery_folder)) {}
    ~Storage();
    Storage(const Storage&) = delete;
    Storage& operator=(const Storage&) = delete;

    void run(std::function<void()> task);
    const RecoveryStore& recovery() const { return recovery_; }

private:
    void work();

    RecoveryStore recovery_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> tasks_;
    bool finish_ = false;
    std::jthread thread_; // starts with the first task
};

} // namespace ord
