// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/brackets.h"

#include <algorithm>

namespace ord {
namespace {

constexpr std::string_view opening = "([{";
constexpr std::string_view closing = ")]}";

bool in_text(const SyntaxSpans& spans, std::size_t offset) {
    const auto span = std::ranges::upper_bound(spans, offset, {}, &SyntaxSpan::end);
    return span != spans.end() && span->begin <= offset &&
           (span->kind == SyntaxKind::String || span->kind == SyntaxKind::Comment);
}

std::optional<std::size_t> match_of(const Text& text, std::size_t bracket,
                                    const SyntaxSpans& spans) {
    const char here = text.substr(bracket, 1).front();
    const bool forward = opening.contains(here);
    const char other = forward ? closing[opening.find(here)] : opening[closing.find(here)];
    const std::size_t begin = forward ? bracket : bracket - std::min(bracket, bracket_reach);
    const std::size_t end = forward ? std::min(bracket + bracket_reach, text.size()) : bracket + 1;
    const std::string part = text.substr(begin, end - begin);
    const bool quoted = in_text(spans, bracket);
    std::size_t depth = 0;
    for (std::size_t i = 0; i < part.size(); ++i) {
        const std::size_t at = forward ? i : part.size() - 1 - i;
        if ((part[at] != here && part[at] != other) || in_text(spans, begin + at) != quoted) {
            continue;
        }
        depth = part[at] == here ? depth + 1 : depth - 1;
        if (depth == 0) {
            return begin + at;
        }
    }
    return std::nullopt;
}

} // namespace

std::optional<BracketPair> matching_bracket(const Text& text, std::size_t caret,
                                            const SyntaxSpans& spans) {
    for (const bool before : {true, false}) {
        if (before ? caret == 0 : caret >= text.size()) {
            continue;
        }
        const std::size_t at = before ? caret - 1 : caret;
        const char c = text.substr(at, 1).front();
        if (opening.contains(c) || closing.contains(c)) {
            if (const auto match = match_of(text, at, spans)) {
                return BracketPair{.bracket = at, .match = *match};
            }
        }
    }
    return std::nullopt;
}

} // namespace ord
