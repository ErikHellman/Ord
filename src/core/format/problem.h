// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/format/format.h"

namespace ord::format {

// Ends a formatter. Never leaves format_text().
struct Stop {
    FormatProblem problem;
};

} // namespace ord::format
