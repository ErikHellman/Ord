// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/syntax.h"

#include <QLatin1StringView>

#include <filesystem>
#include <optional>

namespace ord {

// The icon of a file. The shape is the kind of the file, and the color is its language.
struct FileIcon {
    QLatin1StringView shape;
    std::optional<SyntaxKind> color; // without one, a quiet gray
};
// Looks only at the name.
FileIcon icon_of(const std::filesystem::path& file);

} // namespace ord
