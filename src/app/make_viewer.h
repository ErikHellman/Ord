// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <filesystem>
#include <string_view>

class QObject;

namespace ord {

class Viewer;

// What shows a file that is no text, by its first bytes. Null if only its bytes can show.
Viewer* make_viewer(const std::filesystem::path& file, std::string_view first, QObject* parent);

} // namespace ord
