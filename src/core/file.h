// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/text.h"

#include <expected>
#include <filesystem>
#include <system_error>

namespace ord {

// Reads a whole file into memory. It is not mapped, because a map would change or
// crash when another program truncates the file.
std::expected<Text, std::error_code> load_file(const std::filesystem::path& path);

} // namespace ord
