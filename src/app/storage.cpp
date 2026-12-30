// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "storage.h"

namespace ord {

Storage::~Storage() {
    {
        const std::scoped_lock lock(mutex_);
        finish_ = true;
    }
    wake_.notify_one();
}

void Storage::run(std::function<void()> task) {
    {
        const std::scoped_lock lock(mutex_);
        tasks_.push_back(std::move(task));
    }
    if (!thread_.joinable()) {
        thread_ = std::jthread([this] { work(); });
    }
    wake_.notify_one();
}

void Storage::work() {
    std::unique_lock lock(mutex_);
    while (true) {
        wake_.wait(lock, [this] { return finish_ || !tasks_.empty(); });
        if (tasks_.empty()) {
            return;
        }
        const std::function<void()> task = std::move(tasks_.front());
        tasks_.pop_front();
        lock.unlock();
        task();
        lock.lock();
    }
}

} // namespace ord
