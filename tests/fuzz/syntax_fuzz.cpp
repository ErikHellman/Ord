// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// Colors of any text in any language, also after a change.
#include "core/language.h"
#include "core/lexer.h"
#include "core/syntax.h"
#include "core/text_buffer.h"
#include "fuzz.h"

#include <array>

namespace {

void check_spans(const ord::SyntaxSpans& spans, std::size_t size) {
    std::size_t end = 0;
    for (const ord::SyntaxSpan& span : spans) {
        fuzz::check(span.begin >= end && span.begin < span.end && span.end <= size);
        end = span.end;
    }
}

} // namespace

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    static const bool ready = [] {
        ord::Grammar::set_folder(ORD_GRAMMAR_FOLDER);
        return true;
    }();
    static_cast<void>(ready);
    fuzz::Input input(data, size);
    const auto languages = ord::languages();
    const ord::Language& language = languages[input.byte() % languages.size()];
    const std::size_t offset = input.number(4000);
    const std::size_t removed = input.number(100);
    const std::string_view inserted = input.bytes(input.byte() % 32);
    ord::TextBuffer buffer{ord::Text(input.rest())};
    const std::size_t all = buffer.text().size();
    check_spans(ord::simple_spans(language, buffer.text(), 0, all), all);
    check_spans(ord::simple_spans(language, buffer.text(), all / 3, all / 2), all);

    const auto grammar = ord::Grammar::of(language);
    if (!grammar) {
        return 0;
    }
    const auto tree = ord::SyntaxTree::parse(grammar, buffer.text());
    if (!tree) {
        return 0;
    }
    ord::SyntaxSpans spans = tree->spans(0, all);
    check_spans(spans, all);

    const std::size_t begin = std::min(offset, all);
    const std::array edits{ord::Edit{
        .offset = begin, .removed = std::min(removed, all - begin), .inserted = inserted}};
    const ord::Change change = buffer.edit(edits);
    const std::size_t now = buffer.text().size();
    ord::move_spans(spans, change);
    check_spans(spans, now);
    if (const auto later = tree->edited(buffer.text(), change)) {
        check_spans(later->spans(0, now), now);
    }
    return 0;
}
