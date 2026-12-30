// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <filesystem>
#include <string_view>

class QObject;

namespace ord {

class Viewer;

struct MadeViewer {
    Viewer* viewer = nullptr;
    std::string_view kind; // as in the list of core/usage.h
    std::string_view format;
};

// What shows a file that is no text, by its first bytes. The viewer is null if only its bytes can
// show.
MadeViewer make_viewer(const std::filesystem::path& file, std::string_view first, QObject* parent);

} // namespace ord
