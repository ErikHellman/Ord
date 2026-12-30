// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace ord {

// What Ord can count. This list is complete: usage_values() refuses all that is not in it, so no
// file name, path, host or text can get into an event. docs/privacy.md has the same list, and a
// test compares the two.
struct UsageProperty {
    enum class Kind : std::uint8_t {
        OneOf,    // `words`, and "other" for anything else if that is one of them
        Language, // an id of languages()
        Command,  // the name of a command of Ord
        Article,  // the name of an article of the help
        Flag,
        Number,
        Query, // what the user typed in the search of the help, see reportable_query()
    };
    std::string_view name;
    Kind kind = Kind::OneOf;
    std::string_view words; // separated by '|'
    bool optional = false;
};

struct UsageEvent {
    std::string_view name;
    std::span<const UsageProperty> properties;
};

std::span<const UsageEvent> usage_events();

// The names that only the program knows
struct UsageNames {
    std::vector<std::string> commands;
    std::vector<std::string> articles;
};

using UsageValue = std::variant<bool, int, double, std::string>;
using UsageValues = std::vector<std::pair<std::string_view, UsageValue>>;

// The properties of this event as a JSON object. Nothing if the list above does not allow them.
std::optional<std::string> usage_values(std::string_view event, const UsageValues& values,
                                        const UsageNames& names);

// "10-100 KB" and so on
std::string_view size_class(std::uintmax_t bytes);

// The text of a search in the help, at most 100 characters. Nothing if it can be something
// personal: an address, a path, a file, a host, a long number or a key.
std::optional<std::string> reportable_query(std::string_view typed);

} // namespace ord
