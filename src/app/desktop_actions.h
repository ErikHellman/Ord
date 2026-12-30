// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QString>

#include <filesystem>

namespace ord {

// Opens the file manager of the desktop with this file or folder selected.
void show_in_file_manager(const std::filesystem::path& path);
void copy_text(const QString& text);

} // namespace ord
