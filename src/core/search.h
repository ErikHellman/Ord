// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/text_buffer.h"

#include <expected>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace ord {

struct SearchQuery {
    std::string text;
    bool match_case = false;
    bool regex = false; // Perl syntax. ^ and $ match at each line.
    bool operator==(const SearchQuery&) const = default;
};

struct Match {
    std::size_t begin = 0;
    std::size_t end = 0;
    bool operator==(const Match&) const = default;
};

struct Matches {
    std::vector<Match> list;  // ascending, without overlap
    bool more = false;        // there are more than the limit
    bool too_complex = false; // the pattern needs too much time, so the list ends early
};

// What Replace All puts in the text. Many replacements close together become one edit.
struct Replacements {
    std::shared_ptr<const std::string> content; // the edits point into it
    std::vector<Edit> edits;
    std::size_t count = 0;
};

// The text as one block of memory. Copies it to `storage` only if it was edited.
std::string_view contiguous(const Text& text, std::string& storage);

// A compiled search. Any number of threads can use one at a time.
class Pattern {
public:
    // The error is a sentence in English.
    static std::expected<Pattern, std::string> compile(const SearchQuery& query);

    Matches find_all(const Text& text, std::size_t limit, const std::stop_token& stop = {}) const;

    // With a regular expression, $1 or ${1} in `with` is a group, ${name} a named group, $0 the
    // match, and \n, \t, \$ and \\ are characters. The error is about a group that is missing.
    std::expected<void, std::string> check_replacement(std::string_view with) const;
    // The new text for one match, or nothing if there is no match at this place any more.
    std::optional<std::string> replacement(const Text& text, const Match& match,
                                           std::string_view with) const;
    // Nothing if it was stopped or the pattern is too complex.
    std::optional<Replacements> replace_all(const Text& text, std::string_view with,
                                            const std::stop_token& stop = {}) const;

private:
    struct Code;
    struct Part; // of a replacement: characters or a group
    std::expected<std::vector<Part>, std::string> parse(std::string_view with) const;

    std::shared_ptr<const Code> code_;
    bool regex_ = false;
};

} // namespace ord
