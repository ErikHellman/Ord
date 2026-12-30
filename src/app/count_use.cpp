// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "count_use.h"

#include <utility>

namespace ord {
namespace {

UsageSink& sink() {
    static UsageSink the_sink;
    return the_sink;
}

} // namespace

void count_use(std::string_view event, const UsageValues& values) {
    if (sink()) {
        sink()(event, values);
    }
}

void set_usage_sink(UsageSink to) {
    sink() = std::move(to);
}

} // namespace ord
