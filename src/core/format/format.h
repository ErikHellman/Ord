// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/file.h"
#include "core/indentation.h"
#include "core/language.h"

#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace ord {

struct FormatRules {
    Indentation indentation{.width = 2};
    int width = 80;
    bool prettier = false; // use its layout
    bool bracket_spacing = true;
    bool single_quote = false;
    bool trailing_comma = true;
    bool final_newline = true;
    std::optional<LineEnding> line_ending;
    // The text is a part of a file: all lines but the first start with `base`, there is no line
    // break at the end, and XML can have more than one element.
    bool part = false;
    std::string base;
};

struct FormatProblem {
    const char* message; // in English, to translate
    std::optional<std::size_t> offset;
};
using Formatted = std::expected<std::string, FormatProblem>;

constexpr std::size_t largest_format = std::size_t{32} * 1024 * 1024;

bool can_format(const Language& language);
// One JSON value on each line
bool is_json_lines(const std::filesystem::path& file);
// Changes only the layout. The text has "\n" as line breaks.
Formatted format_text(const Language& language, std::string_view text, const FormatRules& rules);
// The language of a plain text that starts like JSON or XML
const Language* language_to_format(std::string_view text);

// Reads the Prettier configuration and the .editorconfig files for this file. It runs nothing.
// `chosen` comes from the user, `detected` from the text.
FormatRules read_format_rules(const std::filesystem::path& file, const EditorConfig& config,
                              std::optional<Indentation> chosen,
                              std::optional<Indentation> detected);

} // namespace ord
