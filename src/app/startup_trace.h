// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>

// Startup measurement. Set ORD_TRACE_STARTUP to the CLOCK_MONOTONIC time in
// nanoseconds at which the process was started (or to 1 to count from main), and
// the time of every mark is written to stderr with the first frame that has text.
namespace ord::trace {

std::int64_t now_ns();

void begin();
bool enabled();
std::int64_t origin();
// `name` must be a string literal. Callable from any thread.
void mark(const char* name);
void report();

} // namespace ord::trace
