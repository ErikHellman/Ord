// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/calendar.h"
#include "fuzz.h"
#include "page_check.h"

#include <string_view>

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view text(reinterpret_cast<const char*>(data),
                                size); // NOLINT(*-reinterpret-cast)
    static const ord::DayWords words{
        .day = [](std::chrono::local_days) { return std::string("day"); },
        .time = [](std::chrono::minutes) { return std::string("time"); },
        .zone = ord::find_zone("Europe/Berlin")};
    fuzz::check_page(ord::read_calendar(text, words));
    return 0;
}
