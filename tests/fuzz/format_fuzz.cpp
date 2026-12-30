// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/format/format.h"
#include "fuzz.h"

#include <array>

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    fuzz::Input input(data, size);
    constexpr std::array ids{"json", "jsonc", "yaml", "toml", "xml"};
    const ord::Language& language = *ord::language_by_id(ids.at(input.number(ids.size() - 1)));
    ord::FormatRules rules;
    rules.indentation.width = static_cast<int>(input.number(7)) + 1;
    rules.width = static_cast<int>(input.number(90)) + 1;
    rules.prettier = input.number(1) == 1;
    const std::string_view text = input.rest();
    // Apart from spaces, commas and quotes, all characters stay.
    const auto count = [](std::string_view from) {
        std::array<std::size_t, 256> counts{};
        for (const char c : from) {
            ++counts.at(static_cast<unsigned char>(c));
        }
        for (const char c : std::string_view(" \t\r\n,'\"0123456789")) {
            counts.at(static_cast<unsigned char>(c)) = 0;
        }
        return counts;
    };
    if (const ord::Formatted once = ord::format_text(language, text, rules)) {
        fuzz::check(count(text) == count(*once));
        const ord::Formatted twice = ord::format_text(language, *once, rules);
        fuzz::check(twice.has_value());
        fuzz::check(*twice == *once);
    }
    return 0;
}
