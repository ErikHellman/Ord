// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// Any pattern in any text
#include "core/search.h"
#include "core/text_buffer.h"
#include "fuzz.h"

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    fuzz::Input input(data, size);
    const std::uint8_t options = input.byte();
    const std::string_view pattern = input.bytes(input.byte() % 64);
    const std::string_view with = input.bytes(input.byte() % 16);
    const auto compiled = ord::Pattern::compile({.text = std::string(pattern),
                                                 .match_case = (options & 1U) != 0,
                                                 .regex = (options & 2U) != 0});
    if (!compiled) {
        fuzz::check(!compiled.error().empty());
        return 0;
    }
    const ord::Text text(input.rest());
    const ord::Matches matches = compiled->find_all(text, 1000);
    std::size_t end = 0;
    for (const ord::Match& match : matches.list) {
        fuzz::check(match.begin >= end && match.begin <= match.end && match.end <= text.size());
        end = match.end;
    }
    if (!compiled->check_replacement(with)) {
        return 0;
    }
    if (!matches.list.empty()) {
        compiled->replacement(text, matches.list.front(), with);
    }
    if (const auto all = compiled->replace_all(text, with)) {
        ord::TextBuffer buffer(text);
        buffer.edit(all->edits);
        fuzz::check(matches.more || matches.too_complex || all->count == matches.list.size());
        if (!all->edits.empty()) {
            buffer.undo();
        }
        fuzz::check(buffer.text().str() == input.rest());
    }
    return 0;
}
