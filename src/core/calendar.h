// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/moment.h"
#include "core/page.h"

#include <stop_token>
#include <string_view>

namespace ord {

// The events and the tasks of an iCalendar text, from the first to the last
Page read_calendar(std::string_view text, const DayWords& words, const std::stop_token& stop = {});

} // namespace ord
