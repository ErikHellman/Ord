// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/usage.h"

#include <functional>

namespace ord {

// Counts that something was used, if the user has not turned that off. Only what is in the list of
// core/usage.h, and nothing at all in a build that cannot send. On the thread of the windows.
void count_use(std::string_view event, const UsageValues& values = {});

// Where it goes. Nowhere at first.
using UsageSink = std::function<void(std::string_view event, const UsageValues& values)>;
void set_usage_sink(UsageSink sink);

} // namespace ord
