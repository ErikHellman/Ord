// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/text.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace ord {

// One level of indentation.
struct Indentation {
    bool tabs = false;
    int width = 4; // spaces of a level, or of a tab
    bool operator==(const Indentation&) const = default;
};
inline constexpr int widest_indentation = 8;

// What .editorconfig files say about one file.
struct EditorConfig {
    std::optional<bool> tabs;
    std::optional<int> indent_size;
    std::optional<int> tab_width;
    std::optional<int> max_line_length;
    std::optional<bool> final_newline;
    std::optional<std::string> end_of_line; // "lf", "crlf" or "cr"

    // The indentation, if the files say something about it.
    std::optional<Indentation> indentation() const;
};

// Looks at the first indented lines. Nothing if there are none.
std::optional<Indentation> detect_indentation(const Text& text);

// The rules for a file from the .editorconfig files in its folder and the folders above it.
EditorConfig read_editorconfig(const std::filesystem::path& file);
// Adds the rules of one file to `config`, which has priority. `path` is that of the document from
// the folder of this file, with '/'. True if no folder above counts.
bool add_editorconfig(std::string_view content, std::string_view path, EditorConfig& config);
// The patterns of a section, like *.{js,ts} or src/**.
bool matches_glob(std::string_view pattern, std::string_view path);

} // namespace ord
