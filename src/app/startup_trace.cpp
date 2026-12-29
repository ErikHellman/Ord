// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "startup_trace.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <print>

namespace ord::trace {
namespace {

struct Mark {
    const char* name;
    std::int64_t time;
};

std::array<Mark, 32> marks;
std::atomic<std::size_t> used = 0;
std::int64_t started = 0; // 0 means disabled

} // namespace

std::int64_t now_ns() {
    timespec time{};
    clock_gettime(CLOCK_MONOTONIC, &time);
    return (std::int64_t{time.tv_sec} * 1'000'000'000) + time.tv_nsec;
}

void begin() {
    // Runs first in main, before there are other threads.
    if (const char* value = std::getenv("ORD_TRACE_STARTUP")) { // NOLINT(concurrency-mt-unsafe)
        started = std::strtoll(value, nullptr, 10);
        if (started == 1) {
            started = now_ns();
        }
    }
    mark("main");
}

bool enabled() {
    return started != 0;
}
std::int64_t origin() {
    return started;
}

void mark(const char* name) {
    if (!enabled()) {
        return;
    }
    const std::size_t index = used.fetch_add(1);
    if (index < marks.size()) {
        marks[index] = {.name = name, .time = now_ns()};
    }
}

void report() {
    if (!enabled()) {
        return;
    }
    const std::size_t count = std::min(used.load(), marks.size());
    for (std::size_t i = 0; i < count; ++i) {
        std::println(stderr, "ord-trace {} {:.3f}", marks[i].name,
                     static_cast<double>(marks[i].time - started) / 1e6);
    }
}

} // namespace ord::trace
