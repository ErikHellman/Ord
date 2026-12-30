// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/page.h"

#include <chrono>
#include <functional>
#include <string>
#include <string_view>

namespace ord {

// How days and times are written, and in which time zone
struct DayWords {
    std::function<std::string(std::chrono::local_days)> day;
    std::function<std::string(std::chrono::minutes)> time; // since midnight
    const std::chrono::time_zone* zone = nullptr;          // null for UTC

    std::string moment(std::chrono::local_seconds at) const; // both
};

std::chrono::local_seconds to_local(std::chrono::sys_seconds at,
                                    const std::chrono::time_zone* zone);
// Null if the system does not know it
const std::chrono::time_zone* find_zone(std::string_view name);

// Text without a format: its lines stay, > begins a quote, and addresses become links.
void add_plain_text(PageBuilder& page, std::string_view text, bool quotes = false);

} // namespace ord
