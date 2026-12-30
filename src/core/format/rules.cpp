// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// The rules of a folder. Everything here only reads values.
#include "core/format/problem.h"
#include "core/format/yaml.h"

#include <algorithm>
#include <array>
#include <charconv>

namespace ord {
namespace {

constexpr std::size_t largest_configuration = std::size_t{128} * 1024;

// A value of a configuration
struct Setting {
    std::string text;
    std::vector<std::string> names; // empty ones in a list
    std::vector<Setting> parts;

    const Setting* find(std::string_view name) const {
        const auto found = std::ranges::find(names, name);
        return found != names.end() ? &parts[static_cast<std::size_t>(found - names.begin())]
                                    : nullptr;
    }
    void add(std::string name, Setting part) {
        names.push_back(std::move(name));
        parts.push_back(std::move(part));
    }
};

std::string without_quotes(std::string_view text) {
    if (text.size() > 1 && (text.front() == '"' || text.front() == '\'') &&
        text.back() == text.front()) {
        text = text.substr(1, text.size() - 2);
    }
    return std::string(text);
}

Setting setting_of(const format::Value& value) {
    Setting result;
    result.text = without_quotes(value.token);
    for (const format::Item& item : value.items) {
        result.add(without_quotes(item.key), setting_of(item.value));
    }
    return result;
}

Setting setting_of(const format::YamlNode& node) {
    if (node.kind == format::YamlNode::Kind::Flow) {
        return setting_of(node.flow);
    }
    Setting result;
    if (!node.lines.empty()) {
        result.text = without_quotes(node.lines.front());
    }
    for (const format::YamlEntry& entry : node.entries) {
        result.add(without_quotes(entry.key), setting_of(entry.value));
    }
    return result;
}

std::optional<Setting> read_configuration(const std::string& text) {
    try {
        if (const format::Root root = format::read_json(text, true); root.value) {
            return setting_of(*root.value);
        }
        return Setting();
    } catch (const format::Stop&) {
        try {
            return setting_of(format::read_yaml(text).front().root);
        } catch (const format::Stop&) {
            return std::nullopt;
        }
    }
}

struct Found {
    Setting settings;
    std::filesystem::path folder;
};

// The nearest configuration. One that Ord does not read gives no settings.
std::optional<Found> find_prettier(const std::filesystem::path& file) {
    constexpr std::array readable{".prettierrc", ".prettierrc.json", ".prettierrc.yaml",
                                  ".prettierrc.yml", ".prettierrc.json5"};
    constexpr std::array programs{
        ".prettierrc.js",      ".prettierrc.ts",      ".prettierrc.mjs",     ".prettierrc.mts",
        ".prettierrc.cjs",     ".prettierrc.cts",     "prettier.config.js",  "prettier.config.ts",
        "prettier.config.mjs", "prettier.config.mts", "prettier.config.cjs", "prettier.config.cts",
        ".prettierrc.toml"};
    const auto read = [](const std::filesystem::path& path) -> std::optional<Setting> {
        std::error_code error;
        if (const auto size = std::filesystem::file_size(path, error);
            error || size > largest_configuration ||
            !std::filesystem::is_regular_file(path, error)) {
            return std::nullopt;
        }
        const auto content = load_file(path);
        return content ? read_configuration(content->text.str()) : std::nullopt;
    };
    for (std::filesystem::path folder = file.parent_path();; folder = folder.parent_path()) {
        std::error_code error;
        if (const auto package = read(folder / "package.json")) {
            if (const Setting* settings = package->find("prettier")) {
                return Found{.settings = *settings, .folder = folder};
            }
        }
        for (const char* name : readable) {
            if (std::filesystem::exists(folder / name, error)) {
                return Found{.settings = read(folder / name).value_or(Setting()), .folder = folder};
            }
        }
        for (const char* name : programs) {
            if (std::filesystem::exists(folder / name, error)) {
                return Found{.settings = {}, .folder = folder};
            }
        }
        if (folder == folder.parent_path()) {
            return std::nullopt;
        }
    }
}

struct Options {
    std::optional<bool> tabs;
    std::optional<int> tab_width;
    std::optional<int> width;
    std::optional<LineEnding> line_ending;
};

void apply(const Setting& settings, FormatRules& rules, Options& options) {
    const auto number = [&](std::string_view name, std::optional<int>& to, int most) {
        if (const Setting* found = settings.find(name)) {
            int value = 0;
            const char* const end = found->text.data() + found->text.size();
            if (std::from_chars(found->text.data(), end, value).ptr == end && value >= 1 &&
                value <= most) {
                to = value;
            }
        }
    };
    const auto truth = [&](std::string_view name, auto& to) {
        if (const Setting* found = settings.find(name);
            found != nullptr && (found->text == "true" || found->text == "false")) {
            to = found->text == "true";
        }
    };
    number("tabWidth", options.tab_width, widest_indentation);
    number("printWidth", options.width, 1'000);
    truth("useTabs", options.tabs);
    truth("bracketSpacing", rules.bracket_spacing);
    truth("singleQuote", rules.single_quote);
    if (const Setting* found = settings.find("trailingComma")) {
        rules.trailing_comma = found->text != "none";
    }
    if (const Setting* found = settings.find("endOfLine")) {
        options.line_ending = found->text == "lf"     ? std::optional(LineEnding::Lf)
                              : found->text == "crlf" ? std::optional(LineEnding::CrLf)
                              : found->text == "cr"   ? std::optional(LineEnding::Cr)
                                                      : std::nullopt;
    }
}

bool matches(const Setting* patterns, const std::string& path) {
    if (patterns == nullptr) {
        return false;
    }
    const auto one = [&](std::string pattern) {
        if (!pattern.contains('/')) {
            pattern.insert(0, "**/");
        } else if (pattern.starts_with("./")) {
            pattern.erase(0, 2);
        }
        return !pattern.empty() && matches_glob(pattern, path);
    };
    return (!patterns->text.empty() && one(patterns->text)) ||
           std::ranges::any_of(patterns->parts,
                               [&](const Setting& part) { return one(part.text); });
}

} // namespace

FormatRules read_format_rules(const std::filesystem::path& file, const EditorConfig& config,
                              std::optional<Indentation> chosen,
                              std::optional<Indentation> detected) {
    FormatRules rules;
    Options options;
    if (const auto found = file.empty() ? std::nullopt : find_prettier(file)) {
        rules.prettier = true;
        apply(found->settings, rules, options);
        const std::string path = file.lexically_relative(found->folder).generic_string();
        if (const Setting* overrides = found->settings.find("overrides")) {
            for (const Setting& one : overrides->parts) {
                const Setting* const values = one.find("options");
                if (values != nullptr && matches(one.find("files"), path) &&
                    !matches(one.find("excludeFiles"), path)) {
                    apply(*values, rules, options);
                }
            }
        }
    }
    const Indentation usual = config.indentation().value_or(detected.value_or(rules.indentation));
    if (chosen) {
        rules.indentation = *chosen;
    } else if (options.tabs || options.tab_width) {
        rules.indentation = {.tabs = options.tabs.value_or(config.tabs.value_or(false)),
                             .width = options.tab_width.value_or(usual.width)};
    } else {
        rules.indentation = usual;
    }
    rules.width =
        options.width.value_or(std::clamp(config.max_line_length.value_or(80), 20, 1'000));
    rules.final_newline = rules.prettier || config.final_newline.value_or(true);
    rules.line_ending = options.line_ending;
    if (!rules.line_ending && config.end_of_line) {
        rules.line_ending = *config.end_of_line == "crlf" ? LineEnding::CrLf
                            : *config.end_of_line == "cr" ? LineEnding::Cr
                                                          : LineEnding::Lf;
    }
    return rules;
}

} // namespace ord
