// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/syntax.h"

#include "core/file.h"

#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>

#include <dlfcn.h>
#include <tree_sitter/api.h>

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <mutex>
#include <string>
#include <utility>

namespace ord {
namespace {

template <auto Free>
struct Freer {
    template <typename T>
    void operator()(T* pointer) const {
        Free(pointer);
    }
};
using Query = std::unique_ptr<TSQuery, Freer<ts_query_delete>>;
using Cursor = std::unique_ptr<TSQueryCursor, Freer<ts_query_cursor_delete>>;
using Parser = std::unique_ptr<TSParser, Freer<ts_parser_delete>>;
using Regex = std::unique_ptr<pcre2_code, Freer<pcre2_code_free>>;
using MatchData = std::unique_ptr<pcre2_match_data, Freer<pcre2_match_data_free>>;

constexpr std::uint32_t most_matches = 4096; // at a time, in one query
constexpr std::uint32_t regex_match_limit = 100'000;
constexpr std::size_t largest_inner_text = 1'000'000; // of another language in the text
constexpr std::size_t longest_compared_text = 1'000;
constexpr int deepest_nesting = 3; // Markdown, HTML in it, and a script in that

struct GrammarName {
    std::string_view language;
    std::string_view grammar;
};
constexpr std::array grammar_names{
    GrammarName{"c", "c"},
    GrammarName{"cpp", "cpp"},
    GrammarName{"csharp", "csharp"},
    GrammarName{"css", "css"},
    GrammarName{"go", "go"},
    GrammarName{"hcl", "hcl"},
    GrammarName{"html", "html"},
    GrammarName{"java", "java"},
    GrammarName{"javascript", "javascript"},
    GrammarName{"json", "json"},
    GrammarName{"jsonc", "json"},
    GrammarName{"kotlin", "kotlin"},
    GrammarName{"markdown", "markdown"},
    GrammarName{"opentofu", "hcl"},
    GrammarName{"python", "python"},
    GrammarName{"rust", "rust"},
    GrammarName{"shell", "bash"},
    GrammarName{"swift", "swift"},
    GrammarName{"terraform", "hcl"},
    GrammarName{"tsx", "tsx"},
    GrammarName{"typescript", "typescript"},
    GrammarName{"yaml", "yaml"},
    GrammarName{"zig", "zig"},
};

// What the name of a capture means. A name counts for all names that begin with it and a dot.
struct CaptureName {
    std::string_view name;
    SyntaxKind kind;
};
constexpr std::array capture_names{
    CaptureName{"attribute", SyntaxKind::Attribute},
    CaptureName{"boolean", SyntaxKind::Number},
    CaptureName{"character", SyntaxKind::String},
    CaptureName{"character.special", SyntaxKind::Escape},
    CaptureName{"comment", SyntaxKind::Comment},
    CaptureName{"constant", SyntaxKind::Number},
    CaptureName{"constructor", SyntaxKind::Type},
    CaptureName{"delimiter", SyntaxKind::Punctuation},
    CaptureName{"escape", SyntaxKind::Escape},
    CaptureName{"function", SyntaxKind::Function},
    CaptureName{"import", SyntaxKind::Keyword},
    CaptureName{"keyword", SyntaxKind::Keyword},
    CaptureName{"label", SyntaxKind::Attribute},
    CaptureName{"module", SyntaxKind::Type},
    CaptureName{"namespace", SyntaxKind::Type},
    CaptureName{"number", SyntaxKind::Number},
    CaptureName{"operator", SyntaxKind::Punctuation},
    CaptureName{"property", SyntaxKind::Property},
    CaptureName{"punctuation", SyntaxKind::Punctuation},
    CaptureName{"punctuation.special", SyntaxKind::Escape},
    CaptureName{"string", SyntaxKind::String},
    CaptureName{"string.escape", SyntaxKind::Escape},
    CaptureName{"string.regexp", SyntaxKind::Escape},
    CaptureName{"string.special", SyntaxKind::Escape},
    CaptureName{"string.special.key", SyntaxKind::Property},
    CaptureName{"tag", SyntaxKind::Tag},
    CaptureName{"text.emphasis", SyntaxKind::Emphasis},
    CaptureName{"text.literal", SyntaxKind::String},
    CaptureName{"text.reference", SyntaxKind::Function},
    CaptureName{"text.strong", SyntaxKind::Strong},
    CaptureName{"text.title", SyntaxKind::Heading},
    CaptureName{"text.uri", SyntaxKind::Function},
    CaptureName{"type", SyntaxKind::Type},
    CaptureName{"variable.builtin", SyntaxKind::Keyword},
    CaptureName{"variable.member", SyntaxKind::Property},
};

SyntaxKind kind_of(std::string_view capture) {
    while (true) {
        const auto* const found = std::ranges::find(capture_names, capture, &CaptureName::name);
        if (found != capture_names.end()) {
            return found->kind;
        }
        const std::size_t dot = capture.find_last_of('.');
        if (dot == std::string_view::npos) {
            return SyntaxKind::Plain;
        }
        capture = capture.substr(0, dot);
    }
}

// A condition on the text of a capture.
struct Predicate {
    std::uint32_t capture = 0;
    bool inverse = false;
    Regex regex;                                // matches, or
    std::vector<std::string> values;            // is one of these, or
    std::optional<std::uint32_t> other_capture; // is the same as this one
};

struct Rules {
    Query query;
    std::vector<std::vector<Predicate>> predicates; // of each pattern
    std::vector<SyntaxKind> kinds;                  // of each capture
};

Regex compile_regex(std::string_view pattern) {
    int error = 0;
    std::size_t offset = 0;
    return Regex(pcre2_compile(reinterpret_cast<PCRE2_SPTR>(pattern.data()), pattern.size(), 0,
                               &error, &offset, nullptr));
}

std::string_view string_value(const TSQuery* query, std::uint32_t id) {
    std::uint32_t size = 0;
    const char* const value = ts_query_string_value_for_id(query, id, &size);
    return {value, size};
}

std::vector<Predicate> predicates_of(const TSQuery* query, std::uint32_t pattern) {
    std::vector<Predicate> all;
    std::uint32_t count = 0;
    const TSQueryPredicateStep* const steps =
        ts_query_predicates_for_pattern(query, pattern, &count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t begin = i;
        while (steps[i].type != TSQueryPredicateStepTypeDone) {
            ++i;
        }
        const std::span step(steps + begin, i - begin);
        if (step.size() < 3 || step[0].type != TSQueryPredicateStepTypeString ||
            step[1].type != TSQueryPredicateStepTypeCapture) {
            continue; // #set! and the like
        }
        std::string_view name = string_value(query, step[0].value_id);
        Predicate predicate{.capture = step[1].value_id, .inverse = name.starts_with("not-")};
        name.remove_prefix(predicate.inverse ? 4 : 0);
        if (name == "match?" || name == "lua-match?") {
            predicate.regex = compile_regex(string_value(query, step[2].value_id));
        } else if (name == "eq?" && step[2].type == TSQueryPredicateStepTypeCapture) {
            predicate.other_capture = step[2].value_id;
        } else if (name == "eq?" || name == "any-of?") {
            for (const TSQueryPredicateStep& value : step.subspan(2)) {
                predicate.values.emplace_back(string_value(query, value.value_id));
            }
        } else {
            continue;
        }
        all.push_back(std::move(predicate));
    }
    return all;
}

std::optional<Rules> read_rules(const TSLanguage* language, std::string_view source) {
    std::uint32_t offset = 0;
    TSQueryError error = TSQueryErrorNone;
    Rules rules;
    rules.query.reset(ts_query_new(language, source.data(),
                                   static_cast<std::uint32_t>(source.size()), &offset, &error));
    if (rules.query == nullptr) {
        return std::nullopt;
    }
    const TSQuery* const query = rules.query.get();
    for (std::uint32_t i = 0; i < ts_query_pattern_count(query); ++i) {
        rules.predicates.push_back(predicates_of(query, i));
    }
    for (std::uint32_t i = 0; i < ts_query_capture_count(query); ++i) {
        std::uint32_t size = 0;
        const char* const name = ts_query_capture_name_for_id(query, i, &size);
        rules.kinds.push_back(kind_of({name, size}));
    }
    return rules;
}

std::string node_text(const Text& text, TSNode node) {
    const std::size_t begin = ts_node_start_byte(node);
    const std::size_t end = std::min<std::size_t>(ts_node_end_byte(node), text.size());
    return begin < end ? text.substr(begin, std::min(end - begin, longest_compared_text))
                       : std::string();
}

bool fits(const Predicate& predicate, const TSQueryMatch& match, const Text& text) {
    const std::span captures(match.captures, match.capture_count);
    const auto node = std::ranges::find(captures, predicate.capture, &TSQueryCapture::index);
    if (node == captures.end()) {
        return true;
    }
    const std::string value = node_text(text, node->node);
    bool same = false;
    if (predicate.regex != nullptr) {
        const MatchData data(pcre2_match_data_create_from_pattern(predicate.regex.get(), nullptr));
        const std::unique_ptr<pcre2_match_context, Freer<pcre2_match_context_free>> context(
            pcre2_match_context_create(nullptr));
        pcre2_set_match_limit(context.get(), regex_match_limit);
        same = pcre2_match(predicate.regex.get(), reinterpret_cast<PCRE2_SPTR>(value.data()),
                           value.size(), 0, 0, data.get(), context.get()) >= 0;
    } else if (predicate.other_capture) {
        const auto other =
            std::ranges::find(captures, *predicate.other_capture, &TSQueryCapture::index);
        same = other != captures.end() && node_text(text, other->node) == value;
    } else {
        same = std::ranges::contains(predicate.values, value);
    }
    return same != predicate.inverse;
}

// ---------------------------------------------------------------- parse

const char* read_text(void* payload, std::uint32_t offset, TSPoint /*point*/, std::uint32_t* size) {
    const Text& text = *static_cast<const Text*>(payload);
    const std::string_view run = offset < text.size() ? text.run_at(offset) : std::string_view();
    *size = static_cast<std::uint32_t>(run.size());
    return run.data();
}

TSTree* parse_text(const TSLanguage* language, const Text& text, const TSTree* old,
                   std::span<const TSRange> ranges, const std::stop_token& stop) {
    if (text.size() > SyntaxTree::largest_text) {
        return nullptr;
    }
    const Parser parser(ts_parser_new());
    if (!ts_parser_set_language(parser.get(), language) ||
        !ts_parser_set_included_ranges(parser.get(), ranges.data(),
                                       static_cast<std::uint32_t>(ranges.size()))) {
        return nullptr;
    }
    // The callbacks do not change these.
    const TSInput input{.payload = const_cast<Text*>(&text),
                        .read = read_text,
                        .encoding = TSInputEncodingUTF8,
                        .decode = nullptr};
    const TSParseOptions options{
        .payload = const_cast<std::stop_token*>(&stop),
        .progress_callback = [](TSParseState* state) {
            return static_cast<const std::stop_token*>(state->payload)->stop_requested();
        }};
    return ts_parser_parse_with_options(parser.get(), old, input, options);
}

TSPoint point_of(const Text& text, std::size_t offset) {
    const std::size_t line = text.line_of(offset);
    return {.row = static_cast<std::uint32_t>(line),
            .column = static_cast<std::uint32_t>(offset - text.line_start(line))};
}

// ---------------------------------------------------------------- colors

struct Found {
    std::size_t begin;
    std::size_t end;
    std::uint32_t pattern;
    SyntaxKind kind;
};

// Calls `use` for each match in a part of the text whose predicates fit.
template <typename Use>
void for_matches(const Rules& rules, const TSTree* tree, const Text& text, std::size_t begin,
                 std::size_t end, Use use) {
    const Cursor cursor(ts_query_cursor_new());
    ts_query_cursor_set_match_limit(cursor.get(), most_matches);
    ts_query_cursor_set_byte_range(cursor.get(), static_cast<std::uint32_t>(begin),
                                   static_cast<std::uint32_t>(end));
    ts_query_cursor_exec(cursor.get(), rules.query.get(), ts_tree_root_node(tree));
    TSQueryMatch match;
    while (ts_query_cursor_next_match(cursor.get(), &match)) {
        if (std::ranges::all_of(rules.predicates[match.pattern_index],
                                [&](const Predicate& one) { return fits(one, match, text); })) {
            use(match);
        }
    }
}

// An inner part covers the outer one. Of two rules for the same part, the later one counts.
SyntaxSpans flatten(std::vector<Found> found, std::size_t begin, std::size_t end) {
    std::ranges::sort(found, [](const Found& a, const Found& b) {
        return a.begin != b.begin ? a.begin < b.begin
               : a.end != b.end   ? a.end > b.end
                                  : a.pattern < b.pattern;
    });
    SyntaxSpans spans;
    const auto add = [&](std::size_t from, std::size_t to, SyntaxKind kind) {
        from = std::max(from, begin);
        to = std::min(to, end);
        if (from >= to || kind == SyntaxKind::Plain) {
            return;
        }
        if (!spans.empty() && spans.back().end == from && spans.back().kind == kind) {
            spans.back().end = to;
        } else {
            spans.push_back({.begin = from, .end = to, .kind = kind});
        }
    };
    std::vector<Found> open; // from the outside to the inside
    std::size_t done = 0;
    const auto close_until = [&](std::size_t place) {
        while (!open.empty() && open.back().end <= place) {
            add(done, open.back().end, open.back().kind);
            done = std::max(done, open.back().end);
            open.pop_back();
        }
    };
    for (const Found& next : found) {
        close_until(next.begin);
        if (!open.empty()) {
            add(done, next.begin, open.back().kind);
        }
        done = std::max(done, next.begin);
        open.push_back(next);
        // Nodes never overlap in part, but parts of other languages could.
        if (open.size() > 1) {
            open.back().end = std::min(open.back().end, open[open.size() - 2].end);
        }
    }
    close_until(std::numeric_limits<std::size_t>::max());
    return spans;
}

} // namespace

// ---------------------------------------------------------------- grammar

struct Grammar::Data {
    std::string name;
    const TSLanguage* language = nullptr;
    Rules colors;
    Rules inner; // with the parts in other languages
};

namespace {

constexpr std::string_view markdown_inner = R"(
(fenced_code_block (info_string (language) @language) (code_fence_content) @content)
((html_block) @html)
((minus_metadata) @yaml)
((inline) @markdown_inline)
((pipe_table_cell) @markdown_inline)
)";
constexpr std::string_view html_inner = R"(
(script_element (raw_text) @javascript)
(style_element (raw_text) @css)
)";

// The names that people write after ``` in Markdown.
std::shared_ptr<const Grammar> grammar_of_block(const std::string& name) {
    if (const Language* language = language_by_id(name)) {
        return Grammar::of(*language);
    }
    return Grammar::of(language_of("block." + name, {}));
}

std::filesystem::path& grammar_folder() {
    static std::filesystem::path folder;
    return folder;
}

std::shared_ptr<const Grammar> load_grammar(const std::string& name) {
    const std::filesystem::path base = grammar_folder() / name;
    const auto rules = load_bytes(base.string() + ".scm");
    if (!rules) {
        return nullptr;
    }
    // Stays loaded until the program ends.
    void* const module = dlopen((base.string() + ".so").c_str(), RTLD_NOW | RTLD_LOCAL);
    if (module == nullptr) {
        return nullptr;
    }
    const std::string symbol = "tree_sitter_" + (name == "csharp" ? "c_sharp" : name);
    const auto function = reinterpret_cast<const TSLanguage* (*)()>(dlsym(module, symbol.c_str()));
    if (function == nullptr) {
        return nullptr;
    }
    auto data = std::make_unique<Grammar::Data>();
    data->name = name;
    data->language = function();
    auto colors = read_rules(data->language, rules->str());
    auto inner = read_rules(data->language, name == "markdown" ? markdown_inner
                                            : name == "html"   ? html_inner
                                                               : std::string_view());
    if (!colors || !inner) {
        return nullptr;
    }
    data->colors = std::move(*colors);
    data->inner = std::move(*inner);
    return std::make_shared<const Grammar>(std::move(data));
}

struct InnerText {
    std::shared_ptr<const Grammar> grammar;
    TSNode node;
};

std::vector<InnerText> inner_texts(const Grammar::Data& grammar, const TSTree* tree,
                                   const Text& text, std::size_t begin, std::size_t end) {
    std::vector<InnerText> all;
    if (ts_query_pattern_count(grammar.inner.query.get()) == 0) {
        return all;
    }
    for_matches(grammar.inner, tree, text, begin, end, [&](const TSQueryMatch& match) {
        InnerText inner{};
        std::string language;
        for (const TSQueryCapture& capture : std::span(match.captures, match.capture_count)) {
            std::uint32_t size = 0;
            const char* const name =
                ts_query_capture_name_for_id(grammar.inner.query.get(), capture.index, &size);
            const std::string_view kind(name, size);
            if (kind == "language") {
                language = node_text(text, capture.node);
                continue;
            }
            inner.node = capture.node;
            if (kind != "content") {
                inner.grammar = Grammar::named(kind);
            }
        }
        if (!language.empty()) {
            inner.grammar = grammar_of_block(language);
        }
        const std::size_t size = ts_node_end_byte(inner.node) - ts_node_start_byte(inner.node);
        if (inner.grammar != nullptr && size > 0 && size <= largest_inner_text) {
            all.push_back(std::move(inner));
        }
    });
    return all;
}

// The text of a node without its named children, which are marks of the outer language, such as
// the > of a quote in Markdown.
std::vector<TSRange> ranges_of(TSNode node) {
    std::vector<TSRange> ranges;
    TSRange rest{.start_point = ts_node_start_point(node),
                 .end_point = ts_node_end_point(node),
                 .start_byte = ts_node_start_byte(node),
                 .end_byte = ts_node_end_byte(node)};
    for (std::uint32_t i = 0; i < ts_node_named_child_count(node); ++i) {
        const TSNode child = ts_node_named_child(node, i);
        if (ts_node_start_byte(child) > rest.start_byte) {
            TSRange before = rest;
            before.end_byte = ts_node_start_byte(child);
            before.end_point = ts_node_start_point(child);
            ranges.push_back(before);
        }
        rest.start_byte = ts_node_end_byte(child);
        rest.start_point = ts_node_end_point(child);
    }
    if (rest.start_byte < rest.end_byte) {
        ranges.push_back(rest);
    }
    return ranges;
}

void collect(const Grammar::Data& grammar, const TSTree* tree, const Text& text, std::size_t begin,
             std::size_t end, std::uint32_t depth, std::vector<Found>& found) {
    // The rules of an inner text come after all rules of the outer one.
    constexpr std::uint32_t patterns_of_a_grammar = 100'000;
    for_matches(grammar.colors, tree, text, begin, end, [&](const TSQueryMatch& match) {
        for (const TSQueryCapture& capture : std::span(match.captures, match.capture_count)) {
            const std::size_t from = ts_node_start_byte(capture.node);
            const std::size_t to = ts_node_end_byte(capture.node);
            if (to > begin && from < end && to > from) {
                found.push_back({.begin = from,
                                 .end = to,
                                 .pattern = match.pattern_index + (depth * patterns_of_a_grammar),
                                 .kind = grammar.colors.kinds[capture.index]});
            }
        }
    });
    if (depth >= deepest_nesting) {
        return;
    }
    for (const InnerText& inner : inner_texts(grammar, tree, text, begin, end)) {
        const std::vector<TSRange> ranges = ranges_of(inner.node);
        if (ranges.empty()) {
            continue;
        }
        const std::unique_ptr<TSTree, Freer<ts_tree_delete>> inner_tree(
            parse_text(inner.grammar->data().language, text, nullptr, ranges, {}));
        if (inner_tree == nullptr) {
            continue;
        }
        // Code has no color of the outer language. Text of a heading does.
        const bool code = inner.grammar->data().name != "markdown_inline";
        for (const TSRange& range : std::span(ranges).first(code ? ranges.size() : 0)) {
            found.push_back({.begin = range.start_byte,
                             .end = range.end_byte,
                             .pattern = (depth + 1) * patterns_of_a_grammar,
                             .kind = SyntaxKind::Plain});
        }
        collect(inner.grammar->data(), inner_tree.get(), text,
                std::max<std::size_t>(begin, ts_node_start_byte(inner.node)),
                std::min<std::size_t>(end, ts_node_end_byte(inner.node)), depth + 1, found);
    }
}

} // namespace

Grammar::Grammar(std::unique_ptr<const Data> data) : data_(std::move(data)) {}
Grammar::~Grammar() = default;

void Grammar::set_folder(std::filesystem::path folder) {
    grammar_folder() = std::move(folder);
}

std::shared_ptr<const Grammar> Grammar::of(const Language& language) {
    const auto* const found = std::ranges::find(grammar_names, language.id, &GrammarName::language);
    return found != grammar_names.end() ? named(found->grammar) : nullptr;
}

std::shared_ptr<const Grammar> Grammar::named(std::string_view name) {
    static std::mutex mutex;
    static std::map<std::string, std::shared_ptr<const Grammar>, std::less<>> loaded;
    const std::scoped_lock lock(mutex);
    auto found = loaded.find(name);
    if (found == loaded.end()) {
        std::string key(name);
        auto grammar = load_grammar(key);
        found = loaded.emplace(std::move(key), std::move(grammar)).first;
    }
    return found->second;
}

void move_spans(SyntaxSpans& spans, const Change& change) {
    const std::size_t old_end = change.offset + change.removed;
    std::erase_if(spans, [&](SyntaxSpan& span) {
        if (span.end < change.offset) {
            return false;
        }
        const bool grows = span.kind == SyntaxKind::Comment || span.kind == SyntaxKind::Heading;
        if (span.begin >= old_end) {
            span.begin = span.begin - change.removed + change.inserted;
            span.end = span.end - change.removed + change.inserted;
        } else if (span.end > old_end || (span.end == old_end && grows)) {
            // A change over the begin leaves the rest.
            span.begin = span.begin <= change.offset ? span.begin : change.offset + change.inserted;
            span.end = span.end - change.removed + change.inserted;
        } else if (span.begin < change.offset) {
            span.end = change.offset;
        } else {
            return true;
        }
        return span.begin >= span.end;
    });
}

// ---------------------------------------------------------------- tree

SyntaxTree::SyntaxTree(std::shared_ptr<const Grammar> grammar, Text text, TSTree* tree)
    : grammar_(std::move(grammar)), tree_(tree, ts_tree_delete), text_(std::move(text)) {}

std::optional<SyntaxTree> SyntaxTree::parse(std::shared_ptr<const Grammar> grammar,
                                            const Text& text, const std::stop_token& stop) {
    if (grammar == nullptr) {
        return std::nullopt;
    }
    TSTree* const tree = parse_text(grammar->data().language, text, nullptr, {}, stop);
    return tree != nullptr ? std::optional(SyntaxTree(std::move(grammar), text, tree))
                           : std::nullopt;
}

std::optional<SyntaxTree> SyntaxTree::edited(const Text& text, const Change& change,
                                             const std::stop_token& stop) const {
    if (tree_ == nullptr) {
        return std::nullopt;
    }
    const std::size_t old_end = change.offset + change.removed;
    const std::size_t new_end = change.offset + change.inserted;
    const TSInputEdit edit{.start_byte = static_cast<std::uint32_t>(change.offset),
                           .old_end_byte = static_cast<std::uint32_t>(old_end),
                           .new_end_byte = static_cast<std::uint32_t>(new_end),
                           .start_point = point_of(text_, change.offset),
                           .old_end_point = point_of(text_, old_end),
                           .new_end_point = point_of(text, new_end)};
    const std::unique_ptr<TSTree, Freer<ts_tree_delete>> old(ts_tree_copy(tree_.get()));
    ts_tree_edit(old.get(), &edit);
    TSTree* const tree = parse_text(grammar_->data().language, text, old.get(), {}, stop);
    return tree != nullptr ? std::optional(SyntaxTree(grammar_, text, tree)) : std::nullopt;
}

SyntaxSpans SyntaxTree::spans(std::size_t begin, std::size_t end) const {
    if (tree_ == nullptr || begin >= end) {
        return {};
    }
    std::vector<Found> found;
    collect(grammar_->data(), tree_.get(), text_, begin, std::min(end, text_.size()), 0, found);
    return flatten(std::move(found), begin, end);
}

} // namespace ord
