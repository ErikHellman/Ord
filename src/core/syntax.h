// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/language.h"
#include "core/text_buffer.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <vector>

struct TSTree;

namespace ord {

enum class SyntaxKind : std::uint8_t {
    Plain,
    Keyword,
    String,
    Number,
    Comment,
    Function,
    Type,
    Property,
    Tag,
    Attribute,
    Punctuation,
    Heading,
    Escape,
    Strong,
    Emphasis,
};

struct SyntaxSpan {
    std::size_t begin;
    std::size_t end;
    SyntaxKind kind;
    bool operator==(const SyntaxSpan&) const = default;
};
// Ascending, without overlap. Text without a span is plain.
using SyntaxSpans = std::vector<SyntaxSpan>;
// Moves the spans with the text, until there are new ones. Typing in a span or at the end of a
// comment makes it longer.
void move_spans(SyntaxSpans& spans, const Change& change);

// A parser with its color rules, loaded from a module.
class Grammar {
public:
    // The grammar of a language, or null if there is none. Loads it at the first call, which
    // takes some milliseconds. For any thread.
    static std::shared_ptr<const Grammar> of(const Language& language);
    static std::shared_ptr<const Grammar> named(std::string_view name);
    // Where the modules are. Call it before the first use.
    static void set_folder(std::filesystem::path folder);

    struct Data;
    explicit Grammar(std::unique_ptr<const Data> data);
    ~Grammar();
    Grammar(const Grammar&) = delete;
    Grammar& operator=(const Grammar&) = delete;
    const Data& data() const { return *data_; }

private:
    std::unique_ptr<const Data> data_;
};

// The structure of one text. A copy costs one reference count.
class SyntaxTree {
public:
    static constexpr std::size_t largest_text = 10'000'000;
    // The tree of a Markdown text needs about 80 times the size of the text, all others up to 25.
    static constexpr std::size_t largest_in(std::string_view language) {
        return language == "markdown" ? 1'500'000 : largest_text;
    }

    SyntaxTree() = default;
    // Nothing if it was stopped, or if the text is too large.
    static std::optional<SyntaxTree> parse(std::shared_ptr<const Grammar> grammar, const Text& text,
                                           const std::stop_token& stop = {});
    // Parses again after `change`, which made `text` from the text of this tree.
    std::optional<SyntaxTree> edited(const Text& text, const Change& change,
                                     const std::stop_token& stop = {}) const;

    explicit operator bool() const { return tree_ != nullptr; }
    const Text& text() const { return text_; }
    // The colors of a part of the text, also of other languages in it.
    SyntaxSpans spans(std::size_t begin, std::size_t end) const;

private:
    SyntaxTree(std::shared_ptr<const Grammar> grammar, Text text, TSTree* tree);

    std::shared_ptr<const Grammar> grammar_;
    std::shared_ptr<TSTree> tree_;
    Text text_;
};

} // namespace ord
