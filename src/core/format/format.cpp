// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/format/format.h"

#include "core/format/problem.h"
#include "core/format/tree.h"

#include <algorithm>
#include <array>

namespace ord {

bool can_format(const Language& language) {
    constexpr std::array ids{"json", "jsonc", "yaml", "toml", "xml"};
    return std::ranges::contains(ids, language.id);
}

bool is_json_lines(const std::filesystem::path& file) {
    return file.extension() == ".jsonl" || file.extension() == ".ndjson";
}

Formatted format_text(const Language& language, std::string_view text, const FormatRules& rules) {
    if (!can_format(language)) {
        return std::unexpected(
            FormatProblem{.message = "Ord formats JSON, YAML, TOML and XML", .offset = {}});
    }
    if (text.size() > largest_format) {
        return std::unexpected(
            FormatProblem{.message = "This text is too large to format", .offset = {}});
    }
    if (text.find_first_not_of(" \t\r\n") == std::string_view::npos) {
        return std::string(text);
    }
    try {
        const std::string_view id = language.id;
        std::string result = id == "json" || id == "jsonc"
                                 ? format::format_json(text, rules, id == "jsonc")
                             : id == "yaml" ? format::format_yaml(text, rules)
                             : id == "toml" ? format::format_toml(text, rules)
                                            : format::format_xml(text, rules);
        if (rules.final_newline && !rules.part) {
            result += '\n';
        }
        return result;
    } catch (const format::Stop& stop) {
        return std::unexpected(stop.problem);
    }
}

const Language* language_to_format(std::string_view text) {
    const std::size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string_view::npos) {
        return nullptr;
    }
    text.remove_prefix(begin);
    if (text.front() == '{' || text.front() == '[') {
        return language_by_id("json");
    }
    const bool tag = text.size() > 1 && text.front() == '<' &&
                     (text[1] == '?' || text[1] == '!' || (text[1] >= 'a' && text[1] <= 'z') ||
                      (text[1] >= 'A' && text[1] <= 'Z'));
    return tag ? language_by_id("xml") : nullptr;
}

} // namespace ord
