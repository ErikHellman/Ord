// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace ord {

// Writes a file when the program crashes, for read_crash_report(): the addresses of the calls, and
// which libraries they are in. Never anything from the memory, which can have the text of the user.
// Then the system goes on as without this. It sends nothing.
//
// All of it is static, because signals belong to the process.
class CrashGuard {
public:
    // The file is crash-<session> in this folder, and there is none until a crash. The session is a
    // UUID. Call it on the main thread, whose stack can overflow.
    static void install(const std::filesystem::path& folder, std::string_view session,
                        std::string_view release);
    // As before install().
    static void remove();
    static bool installed();

    // The report about another thread that does not answer. Empty if it cannot be stopped.
    static std::string report_of(pid_t thread, int milliseconds);
};

// Sees that the thread that made this does not come back to its event loop. Nothing wakes up while
// the program has nothing to do.
class FreezeWatch {
public:
    // Both run on a thread of this object. `began` gets the report, and `ended` gets one with the
    // whole time.
    struct Then {
        std::function<void(const std::string& report)> began;
        std::function<void(const std::string& report)> ended;
    };
    FreezeWatch(std::chrono::milliseconds limit, Then then);
    ~FreezeWatch();
    FreezeWatch(const FreezeWatch&) = delete;
    FreezeWatch& operator=(const FreezeWatch&) = delete;

    // The event loop has something to do.
    void busy() {
        if ((turn_.load(std::memory_order_relaxed) & 1U) == 0) {
            turn_.fetch_add(1, std::memory_order_release);
            turn_.notify_one();
        }
    }
    // It waits for events.
    void idle() {
        if ((turn_.load(std::memory_order_relaxed) & 1U) != 0) {
            turn_.fetch_add(1, std::memory_order_release);
        }
    }

private:
    static constexpr int steps = 4; // in the limit
    static constexpr int most_reports = 5;

    void watch();
    bool sleep(); // for one step. False at the end.

    pid_t thread_;
    std::chrono::milliseconds step_;
    Then then_;
    std::atomic<std::uint32_t> turn_{0}; // odd while the thread is busy
    std::mutex mutex_;
    std::condition_variable wake_;
    std::atomic<bool> ends_ = false;
    std::thread watcher_;
};

} // namespace ord
