// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/indentation.h"

#include "core/file.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <vector>

namespace ord {
namespace {

constexpr std::size_t lines_to_look_at = 10'000;
constexpr std::size_t indented_lines_to_look_at = 1'000;
constexpr std::size_t longest_leading_space = 256;
constexpr std::size_t largest_editorconfig = 1'000'000;
constexpr int most_glob_steps = 100'000; // a pattern with many stars could need for ever

std::string_view trimmed(std::string_view text) {
    constexpr std::string_view space = " \t\r";
    const std::size_t begin = text.find_first_not_of(space);
    return begin == std::string_view::npos
               ? std::string_view()
               : text.substr(begin, text.find_last_not_of(space) - begin + 1);
}

std::string lower(std::string_view text) {
    std::string result(text);
    std::ranges::transform(result, result.begin(), [](unsigned char c) {
        return static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
    });
    return result;
}

std::optional<int> whole_number(std::string_view text) {
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc() && end == text.data() + text.size() ? std::optional(value)
                                                                    : std::nullopt;
}

class Glob {
public:
    bool match(std::string_view pattern, std::string_view path) {
        if (--steps_ < 0) {
            return false;
        }
        while (!pattern.empty()) {
            const char c = pattern.front();
            if (c == '*') {
                const bool all = pattern.starts_with("**");
                const std::string_view rest = pattern.substr(all ? 2 : 1);
                // "**/" also matches no folder at all.
                if (all && rest.starts_with('/') && match(rest.substr(1), path)) {
                    return true;
                }
                for (std::size_t i = 0;; ++i) {
                    if (match(rest, path.substr(i))) {
                        return true;
                    }
                    if (i == path.size() || (!all && path[i] == '/') || steps_ < 0) {
                        return false;
                    }
                }
            }
            if (c == '{') {
                if (const auto close = closing_brace(pattern)) {
                    return match_choice(pattern.substr(1, *close - 1), pattern.substr(*close + 1),
                                        path);
                }
            }
            if (path.empty()) {
                return false;
            }
            if (c == '[') {
                const std::size_t close = pattern.find(']', 2);
                if (close != std::string_view::npos &&
                    !pattern.substr(1, close - 1).contains('/')) {
                    if (path.front() == '/' ||
                        !in_set(pattern.substr(1, close - 1), path.front())) {
                        return false;
                    }
                    pattern.remove_prefix(close + 1);
                    path.remove_prefix(1);
                    continue;
                }
            }
            if (c == '\\' && pattern.size() > 1) {
                pattern.remove_prefix(1);
            } else if (c == '?' && path.front() != '/') {
                // One character, which can have several bytes
                do {
                    path.remove_prefix(1);
                } while (!path.empty() &&
                         (static_cast<unsigned char>(path.front()) & 0xC0U) == 0x80U);
                pattern.remove_prefix(1);
                continue;
            }
            if (pattern.front() != path.front()) {
                return false;
            }
            pattern.remove_prefix(1);
            path.remove_prefix(1);
        }
        return path.empty();
    }

private:
    static std::optional<std::size_t> closing_brace(std::string_view pattern) {
        int depth = 0;
        for (std::size_t i = 0; i < pattern.size(); ++i) {
            if (pattern[i] == '\\') {
                ++i;
            } else if (pattern[i] == '{') {
                ++depth;
            } else if (pattern[i] == '}' && --depth == 0) {
                return i;
            }
        }
        return std::nullopt;
    }

    static bool in_set(std::string_view set, char c) {
        const bool inverse = set.starts_with('!') || set.starts_with('^');
        if (inverse) {
            set.remove_prefix(1);
        }
        bool found = false;
        for (std::size_t i = 0; i < set.size(); ++i) {
            if (i + 2 < set.size() && set[i + 1] == '-') {
                found = found || (c >= set[i] && c <= set[i + 2]);
                i += 2;
            } else {
                found = found || c == set[i];
            }
        }
        return found != inverse;
    }

    // {a,b} or {1..3}. A single word is not a choice.
    bool match_choice(std::string_view choices, std::string_view rest, std::string_view path) {
        if (const std::size_t dots = choices.find(".."); dots != std::string_view::npos) {
            const auto from = whole_number(choices.substr(0, dots));
            const auto to = whole_number(choices.substr(dots + 2));
            if (from && to) {
                std::size_t digits = path.starts_with('-') ? 1 : 0;
                while (digits < path.size() && path[digits] >= '0' && path[digits] <= '9') {
                    ++digits;
                }
                const auto number = whole_number(path.substr(0, digits));
                return number && *number >= std::min(*from, *to) &&
                       *number <= std::max(*from, *to) && match(rest, path.substr(digits));
            }
        }
        std::vector<std::string_view> all;
        std::size_t begin = 0;
        int depth = 0;
        for (std::size_t i = 0; i < choices.size(); ++i) {
            if (choices[i] == '\\') {
                ++i;
            } else if (choices[i] == '{') {
                ++depth;
            } else if (choices[i] == '}') {
                --depth;
            } else if (choices[i] == ',' && depth == 0) {
                all.push_back(choices.substr(begin, i - begin));
                begin = i + 1;
            }
        }
        all.push_back(choices.substr(begin));
        const auto with = [rest](std::string_view first) { return std::string(first) += rest; };
        if (all.size() == 1) {
            return path.starts_with('{') &&
                   match(with(std::string(all.front()) + "\\}"), path.substr(1));
        }
        return std::ranges::any_of(
            all, [&](std::string_view choice) { return match(with(choice), path); });
    }

    int steps_ = most_glob_steps;
};

} // namespace

std::optional<Indentation> EditorConfig::indentation() const {
    if (!tabs && !indent_size && !tab_width) {
        return std::nullopt;
    }
    const auto in_range = [](int width) { return std::clamp(width, 1, widest_indentation); };
    if (tabs.value_or(false)) {
        return Indentation{.tabs = true,
                           .width = in_range(tab_width.value_or(indent_size.value_or(4)))};
    }
    if (!tabs && !indent_size) {
        return std::nullopt; // the width of a tab alone does not say what to type
    }
    return Indentation{.tabs = false,
                       .width = in_range(indent_size.value_or(tab_width.value_or(4)))};
}

std::optional<Indentation> detect_indentation(const Text& text) {
    std::array<int, widest_indentation + 1> steps{};
    std::size_t with_tab = 0;
    std::size_t indented = 0;
    int previous = 0;
    const std::size_t lines = std::min(text.line_count(), lines_to_look_at);
    for (std::size_t line = 0; line < lines && indented < indented_lines_to_look_at; ++line) {
        const std::size_t begin = text.line_start(line);
        const std::string start =
            text.substr(begin, std::min(text.line_end(line) - begin, longest_leading_space));
        const std::size_t space = start.find_first_not_of(" \t");
        if (space == std::string::npos) {
            continue; // an empty line says nothing
        }
        if (space > 0) {
            ++indented;
        }
        if (start.front() == '\t') {
            ++with_tab;
            continue;
        }
        // " * text" in a comment has one space more than the code.
        if (start[space] == '*') {
            continue;
        }
        const int width = static_cast<int>(space);
        if (width > previous && width - previous <= widest_indentation) {
            ++steps.at(static_cast<std::size_t>(width - previous));
        }
        previous = width;
    }
    if (indented == 0) {
        return std::nullopt;
    }
    if (with_tab * 2 >= indented) {
        return Indentation{.tabs = true, .width = 4};
    }
    // A step of one space is nearly always an accident.
    const auto most = std::max_element(steps.begin() + 2, steps.end());
    if (*most == 0) {
        return steps[1] > 0 ? std::optional(Indentation{.width = 1}) : std::nullopt;
    }
    return Indentation{.width = static_cast<int>(most - steps.begin())};
}

bool matches_glob(std::string_view pattern, std::string_view path) {
    return Glob().match(pattern, path);
}

bool add_editorconfig(std::string_view content, std::string_view path, EditorConfig& config) {
    EditorConfig found;
    bool root = false;
    bool applies = true; // before the first section
    bool in_section = false;
    if (content.starts_with("\xEF\xBB\xBF")) {
        content.remove_prefix(3);
    }
    while (!content.empty()) {
        const std::size_t end = std::min(content.find('\n'), content.size());
        const std::string_view line = trimmed(content.substr(0, end));
        content.remove_prefix(std::min(end + 1, content.size()));
        if (line.empty() || line.front() == '#' || line.front() == ';') {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            std::string pattern(line.substr(1, line.size() - 2));
            // A pattern without a folder counts in all folders.
            if (!pattern.contains('/')) {
                pattern.insert(0, "**/");
            } else if (pattern.starts_with('/')) {
                pattern.erase(0, 1);
            }
            in_section = true;
            applies = matches_glob(pattern, path);
            continue;
        }
        const std::size_t separator = line.find_first_of("=:");
        if (separator == std::string_view::npos) {
            continue;
        }
        const std::string key = lower(trimmed(line.substr(0, separator)));
        const std::string value = lower(trimmed(line.substr(separator + 1)));
        if (!in_section) {
            root = root || (key == "root" && value == "true");
            continue;
        }
        if (!applies) {
            continue;
        }
        // A later section has priority. "unset" takes a value away.
        if (key == "indent_style") {
            found.tabs = value == "tab"     ? std::optional(true)
                         : value == "space" ? std::optional(false)
                                            : std::nullopt;
        } else if (key == "indent_size") {
            found.indent_size = whole_number(value); // "tab" means tab_width
        } else if (key == "tab_width") {
            found.tab_width = whole_number(value);
        } else if (key == "max_line_length") {
            found.max_line_length = whole_number(value);
        } else if (key == "insert_final_newline") {
            found.final_newline = value == "true"    ? std::optional(true)
                                  : value == "false" ? std::optional(false)
                                                     : std::nullopt;
        } else if (key == "end_of_line") {
            found.end_of_line = value == "lf" || value == "crlf" || value == "cr"
                                    ? std::optional(value)
                                    : std::nullopt;
        }
    }
    const auto add = [](auto& to, const auto& from) {
        if (!to) {
            to = from;
        }
    };
    add(config.tabs, found.tabs);
    add(config.indent_size, found.indent_size);
    add(config.tab_width, found.tab_width);
    add(config.max_line_length, found.max_line_length);
    add(config.final_newline, found.final_newline);
    add(config.end_of_line, found.end_of_line);
    return root;
}

EditorConfig read_editorconfig(const std::filesystem::path& file) {
    EditorConfig config;
    for (std::filesystem::path folder = file.parent_path();; folder = folder.parent_path()) {
        const std::filesystem::path candidate = folder / ".editorconfig";
        std::error_code error;
        if (std::filesystem::is_regular_file(candidate, error) &&
            std::filesystem::file_size(candidate, error) <= largest_editorconfig) {
            if (const auto content = load_bytes(candidate);
                content &&
                add_editorconfig(content->str(), file.lexically_relative(folder).generic_string(),
                                 config)) {
                break;
            }
        }
        if (folder == folder.parent_path()) {
            break;
        }
    }
    return config;
}

} // namespace ord
