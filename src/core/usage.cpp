// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/usage.h"

#include "core/json_out.h"
#include "core/language.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <ranges>

namespace ord {
namespace {

using Kind = UsageProperty::Kind;

constexpr std::array launch{
    UsageProperty{.name = "color_theme",
                  .words = "honey|matcha|sakura|tide|lavender|graphite|other"},
    UsageProperty{.name = "appearance", .words = "system|light|dark"},
    UsageProperty{.name = "motion", .words = "system|full|reduced|off"},
    UsageProperty{.name = "wrap_lines", .kind = Kind::Flag},
    UsageProperty{.name = "typing_animations", .kind = Kind::Flag},
    UsageProperty{.name = "custom_font", .kind = Kind::Flag},
    UsageProperty{.name = "text_scale", .kind = Kind::Number},
    UsageProperty{.name = "desktop",
                  .words = "gnome|kde|hyprland|sway|niri|cosmic|xfce|cinnamon|mate|lxqt|budgie|"
                           "pantheon|unity|river|i3|other"},
    UsageProperty{.name = "session", .words = "wayland|x11|other"},
    UsageProperty{.name = "package", .words = "arch|fedora|ubuntu|other"},
};
constexpr std::array file_open{
    UsageProperty{.name = "language", .kind = Kind::Language},
    UsageProperty{.name = "size", .words = "<10 KB|10-100 KB|100 KB-1 MB|1-10 MB|>10 MB"},
};
constexpr std::array viewer_open{
    UsageProperty{.name = "kind",
                  .words = "picture|media|pdf|archive|office|program|midi|font|certificate"},
    UsageProperty{
        .name = "format",
        .words =
            "png|jpeg|gif|tiff|icns|jxl|jp2|psd|exr|qoi|dds|xcf|webp|bmp|ico|avif|heif|"
            "Matroska|WebM|Ogg|MP3|FLAC|CAF|AC-3|AU|MPEG|Windows Media|Flash Video|AMR|WavPack|"
            "Monkey's Audio|RealMedia|WAV|AVI|AIFF|QuickTime|AAC|MPEG-4|MPEG-TS|"
            "7z|bzip2|cab|compress|cpio|deb|gzip|lz4|rar|rpm|tar|xar|xz|zip|zstd|"
            "Word|Excel|PowerPoint|Writer|Calc|Impress|Draw|Pages|Numbers|Keynote|"
            "PDF|MIDI|font|certificate|program|other"},
};
constexpr std::array markdown_preview{UsageProperty{.name = "beside", .kind = Kind::Flag}};
constexpr std::array palette_open{
    UsageProperty{.name = "kind", .words = "palette|go_to_line|language"}};
constexpr std::array find_open{UsageProperty{.name = "replace", .kind = Kind::Flag}};
constexpr std::array split_open{
    UsageProperty{.name = "kind", .words = "tabs|preview"},
    UsageProperty{.name = "source", .words = "sidebar|tab|palette|drag|command|button"},
};
constexpr std::array git_blame{UsageProperty{.name = "on", .kind = Kind::Flag}};
constexpr std::array git_change_revert{
    UsageProperty{.name = "kind", .words = "added|changed|deleted"}};
constexpr std::array pdf_annotate{
    UsageProperty{.name = "tool", .words = "highlight|underline|strikethrough|note|text|pen"}};
constexpr std::array help_search{
    UsageProperty{.name = "query", .kind = Kind::Query},
    UsageProperty{.name = "results", .kind = Kind::Number},
    UsageProperty{.name = "place", .words = "window|palette"},
    UsageProperty{.name = "article", .kind = Kind::Article, .optional = true},
    UsageProperty{.name = "position", .kind = Kind::Number, .optional = true},
};
constexpr std::array help_command{
    UsageProperty{.name = "command", .kind = Kind::Command},
    UsageProperty{.name = "ran", .kind = Kind::Flag},
};
constexpr std::array shortcut_record{UsageProperty{.name = "command", .kind = Kind::Command}};
constexpr std::array shortcut_change{
    UsageProperty{.name = "kind", .words = "set|removed|reset|reset_all"},
    UsageProperty{.name = "command", .kind = Kind::Command, .optional = true},
};
constexpr std::array screen_view{UsageProperty{.name = "screen",
                                               .words = "Settings|Settings Shortcuts|"
                                                        "Keyboard Shortcuts|Help"}};

// The names are those of Kiri, so that both can be compared.
constexpr std::array events{
    UsageEvent{.name = "launch", .properties = launch},
    UsageEvent{.name = "file_open", .properties = file_open},
    UsageEvent{.name = "viewer_open", .properties = viewer_open},
    UsageEvent{.name = "folder_open", .properties = {}},
    UsageEvent{.name = "markdown_preview", .properties = markdown_preview},
    UsageEvent{.name = "svg_preview", .properties = markdown_preview},
    UsageEvent{.name = "table_preview", .properties = markdown_preview},
    UsageEvent{.name = "calendar_preview", .properties = markdown_preview},
    UsageEvent{.name = "mail_preview", .properties = markdown_preview},
    UsageEvent{.name = "rtf_preview", .properties = markdown_preview},
    UsageEvent{.name = "markdown_mermaid", .properties = {}},
    UsageEvent{.name = "palette_open", .properties = palette_open},
    UsageEvent{.name = "find_open", .properties = find_open},
    UsageEvent{.name = "sidebar_find_open", .properties = {}},
    UsageEvent{.name = "split_open", .properties = split_open},
    UsageEvent{.name = "git_blame", .properties = git_blame},
    UsageEvent{.name = "git_change_revert", .properties = git_change_revert},
    UsageEvent{.name = "pdf_annotate", .properties = pdf_annotate},
    UsageEvent{.name = "help_search", .properties = help_search},
    UsageEvent{.name = "help_command", .properties = help_command},
    UsageEvent{.name = "shortcut_record", .properties = shortcut_record},
    UsageEvent{.name = "shortcut_change", .properties = shortcut_change},
    UsageEvent{.name = "screen_view", .properties = screen_view},
};

bool is_one_of(std::string_view words, std::string_view word) {
    return std::ranges::any_of(std::views::split(words, '|'),
                               [word](auto each) { return std::string_view(each) == word; });
}

// The JSON of a value that this property can have
std::optional<std::string> json_of(const UsageProperty& property, const UsageValue& value,
                                   const UsageNames& names) {
    if (property.kind == Kind::Flag) {
        const bool* const flag = std::get_if<bool>(&value);
        return flag != nullptr ? std::optional(*flag ? "true" : "false") : std::nullopt;
    }
    if (property.kind == Kind::Number) {
        if (const int* const whole = std::get_if<int>(&value)) {
            return std::to_string(*whole);
        }
        const double* const number = std::get_if<double>(&value);
        return number != nullptr && std::abs(*number) < 1e6 ? std::optional(json_number(*number))
                                                            : std::nullopt;
    }
    const std::string* const word = std::get_if<std::string>(&value);
    if (word == nullptr) {
        return std::nullopt;
    }
    switch (property.kind) {
    case Kind::OneOf:
        if (is_one_of(property.words, *word)) {
            return json_string(*word);
        }
        return is_one_of(property.words, "other") ? std::optional(json_string("other"))
                                                  : std::nullopt;
    case Kind::Language:
        return language_by_id(*word) != nullptr ? std::optional(json_string(*word)) : std::nullopt;
    case Kind::Command:
        return std::ranges::contains(names.commands, *word) ? std::optional(json_string(*word))
                                                            : std::nullopt;
    case Kind::Article:
        return std::ranges::contains(names.articles, *word) ? std::optional(json_string(*word))
                                                            : std::nullopt;
    default:
        return reportable_query(*word).transform(
            [](const std::string& s) { return json_string(s); });
    }
}

bool is_letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || static_cast<signed char>(c) < 0;
}
bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

} // namespace

std::span<const UsageEvent> usage_events() {
    return events;
}

std::optional<std::string> usage_values(std::string_view event, const UsageValues& values,
                                        const UsageNames& names) {
    const auto* const known = std::ranges::find(events, event, &UsageEvent::name);
    if (known == events.end()) {
        return std::nullopt;
    }
    std::string out = "{";
    std::size_t used = 0;
    for (const UsageProperty& property : known->properties) {
        const auto value =
            std::ranges::find(values, property.name, &UsageValues::value_type::first);
        if (value == values.end()) {
            if (property.optional) {
                continue;
            }
            return std::nullopt;
        }
        const auto json = json_of(property, value->second, names);
        if (!json) {
            return std::nullopt;
        }
        ++used;
        out += (out.size() > 1 ? "," : "") + json_string(property.name) + ":" + *json;
    }
    // One that is not in the list, or is there twice
    return used == values.size() ? std::optional(out + "}") : std::nullopt;
}

std::string_view size_class(std::uintmax_t bytes) {
    return bytes < 10'000       ? "<10 KB"
           : bytes < 100'000    ? "10-100 KB"
           : bytes < 1'000'000  ? "100 KB-1 MB"
           : bytes < 10'000'000 ? "1-10 MB"
                                : ">10 MB";
}

std::optional<std::string> reportable_query(std::string_view typed) {
    const std::size_t first = typed.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return std::nullopt;
    }
    typed = typed.substr(first, typed.find_last_not_of(" \t\r\n") - first + 1);
    if (typed.find_first_of("@/\\~\n\r\t") != std::string_view::npos ||
        std::ranges::count_if(typed, is_digit) > 4) {
        return std::nullopt;
    }
    for (std::size_t i = 1; i + 1 < typed.size(); ++i) { // name.txt, host.example, server:22
        const auto inside = [](char c) { return is_letter(c) || is_digit(c); };
        if ((typed[i] == '.' || typed[i] == ':' || typed[i] == '_') && inside(typed[i - 1]) &&
            inside(typed[i + 1])) {
            return std::nullopt;
        }
    }
    for (const auto part : std::views::split(typed, ' ')) {
        const std::string_view word(part);
        const auto digits = std::ranges::count_if(word, is_digit);
        const auto letters = std::ranges::count_if(word, is_letter);
        if (word.size() > 40 || (digits > 1 && letters > 3)) { // such as a password
            return std::nullopt;
        }
    }
    std::size_t end = 0;
    for (std::size_t characters = 0; end < typed.size() && characters < 100; ++characters) {
        ++end;
        while (end < typed.size() && (static_cast<unsigned char>(typed[end]) & 0xC0U) == 0x80) {
            ++end;
        }
    }
    return std::string(typed.substr(0, end));
}

} // namespace ord
