// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/syntax.h"

#include <optional>

namespace ord {

// The bracket directly before or after a caret, and the one that belongs to it.
struct BracketPair {
    std::size_t bracket;
    std::size_t match;
    bool operator==(const BracketPair&) const = default;
};
// Looks at some 10,000 bytes on each side. Brackets in strings and comments, as `spans` give
// them for this part, belong only to each other.
constexpr std::size_t bracket_reach = 16'384;
std::optional<BracketPair> matching_bracket(const Text& text, std::size_t caret,
                                            const SyntaxSpans& spans);

} // namespace ord
