// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/indentation.h"

#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

namespace ord {

// A format that Ord knows by its file name.
struct Language {
    std::string_view id;         // in settings. Never changes.
    std::string_view name;       // for people
    std::string_view extensions; // separated by spaces, without dots
    std::string_view files;      // complete file names, or endings that start with a dot
    std::string_view programs;   // in a #! line
    std::string_view line_comment;
    std::string_view comment_begin; // where there is no comment up to the end of the line
    std::string_view comment_end;
    std::optional<Indentation> indentation;
};

// All, ordered by name. The first one is Plain Text.
std::span<const Language> languages();
const Language& plain_text();
const Language* language_by_id(std::string_view id);
// By the name of the file, or by its first line. Plain Text if nothing fits.
const Language& language_of(const std::filesystem::path& file, std::string_view first_line);

} // namespace ord
