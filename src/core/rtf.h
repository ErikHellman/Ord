// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/page.h"

#include <stop_token>
#include <string_view>

namespace ord {

// An RTF text with its fonts, colors, tables, pictures and links
Page read_rtf(std::string_view text, const std::stop_token& stop = {});

} // namespace ord
