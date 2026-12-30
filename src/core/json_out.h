// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string>
#include <string_view>

namespace ord {

// With its quotes. Bytes that are not UTF-8 become U+FFFD, because the reader would refuse them.
std::string json_string(std::string_view text);
std::string json_number(double number);

} // namespace ord
