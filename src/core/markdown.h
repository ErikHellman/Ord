// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/page.h"

#include <stop_token>
#include <string_view>

namespace ord {

// The page of a Markdown text, as GitHub shows it: with tables, task lists, strikethrough and
// alerts. Values before the text, between --- or +++ lines, are a table.
Page read_markdown(std::string_view text, const std::stop_token& stop = {});

} // namespace ord
