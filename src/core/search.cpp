// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/search.h"

#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>

#include <algorithm>
#include <array>
#include <charconv>

namespace ord {
namespace {

// A bad pattern can need years. This is about a second.
constexpr std::uint32_t match_limit = 20'000'000;
constexpr std::size_t jit_stack_start = std::size_t{64} * 1024;
constexpr std::size_t jit_stack_limit = std::size_t{8} * 1024 * 1024;
// From this number on, one big edit costs less than many small ones.
constexpr std::size_t many_edits = 10'000;
constexpr std::size_t window = 4096; // around one match

template <auto Free>
struct Freer {
    template <typename T>
    void operator()(T* pointer) const {
        Free(pointer);
    }
};
using MatchData = std::unique_ptr<pcre2_match_data, Freer<pcre2_match_data_free>>;
using MatchContext = std::unique_ptr<pcre2_match_context, Freer<pcre2_match_context_free>>;
using CompileContext = std::unique_ptr<pcre2_compile_context, Freer<pcre2_compile_context_free>>;
using JitStack = std::unique_ptr<pcre2_jit_stack, Freer<pcre2_jit_stack_free>>;
using CompiledCode = std::unique_ptr<pcre2_code, Freer<pcre2_code_free>>;

PCRE2_SPTR units(std::string_view text) {
    static constexpr char nothing = 0;
    return reinterpret_cast<PCRE2_SPTR>(text.data() != nullptr ? text.data() : &nothing);
}

// Goes from match to match in one block of memory.
class Scan {
public:
    Scan(const pcre2_code* code, std::string_view subject)
        : code_(code), subject_(subject),
          data_(pcre2_match_data_create_from_pattern(code, nullptr)),
          context_(pcre2_match_context_create(nullptr)),
          stack_(pcre2_jit_stack_create(jit_stack_start, jit_stack_limit, nullptr)) {
        pcre2_set_match_limit(context_.get(), match_limit);
        pcre2_jit_stack_assign(context_.get(), nullptr, stack_.get());
    }

    // Goes to the next match from `at_`. False if there is none.
    bool next(std::uint32_t options = 0) {
        // After an empty match, the next one is longer or starts later.
        const std::uint32_t not_again = empty_before_ ? PCRE2_NOTEMPTY_ATSTART : 0U;
        const int result = pcre2_match(code_, units(subject_), subject_.size(), at_,
                                       not_again | options, data_.get(), context_.get());
        if (result < 0) {
            failed_ = result != PCRE2_ERROR_NOMATCH;
            return false;
        }
        const std::span<const PCRE2_SIZE> offsets = groups();
        // \K in a lookahead can give an end before the start.
        match_ = {.begin = std::min(offsets[0], offsets[1]), .end = offsets[1]};
        empty_before_ = match_.begin == match_.end;
        // A lookbehind with \K could go backwards for ever.
        if (match_.end < at_) {
            return false;
        }
        at_ = match_.end;
        return true;
    }
    void start_at(std::size_t offset) { at_ = offset; }

    const Match& match() const { return match_; }
    bool failed() const { return failed_; }
    std::string_view group(std::size_t index) const {
        const std::span<const PCRE2_SIZE> offsets = groups();
        const std::size_t begin = offsets[2 * index];
        const std::size_t end = offsets[(2 * index) + 1];
        return begin == PCRE2_UNSET || end < begin ? std::string_view()
                                                   : subject_.substr(begin, end - begin);
    }

private:
    std::span<const PCRE2_SIZE> groups() const {
        return {pcre2_get_ovector_pointer(data_.get()),
                std::size_t{2} * pcre2_get_ovector_count(data_.get())};
    }

    const pcre2_code* code_;
    std::string_view subject_;
    MatchData data_;
    MatchContext context_;
    JitStack stack_;
    std::size_t at_ = 0;
    Match match_;
    bool empty_before_ = false;
    bool failed_ = false;
};

} // namespace

struct Pattern::Code {
    CompiledCode compiled;
};

struct Pattern::Part {
    std::string characters;
    std::optional<std::size_t> group;

    void append_to(std::string& out, const Scan& scan) const {
        out += group ? scan.group(*group) : std::string_view(characters);
    }
};

std::string_view contiguous(const Text& text, std::string& storage) {
    const std::string_view first = text.run_at(0);
    std::size_t size = first.size();
    while (size < text.size()) {
        const std::string_view run = text.run_at(size);
        if (run.data() != first.data() + size) {
            storage.clear();
            storage.reserve(text.size());
            for (std::size_t at = 0; at < text.size();) {
                const std::string_view part = text.run_at(at);
                storage += part;
                at += part.size();
            }
            return storage;
        }
        size += run.size();
    }
    return {first.data(), size}; // NOLINT(bugprone-suspicious-stringview-data-usage)
}

std::expected<Pattern, std::string> Pattern::compile(const SearchQuery& query) {
    const CompileContext context(pcre2_compile_context_create(nullptr));
    pcre2_set_newline(context.get(), PCRE2_NEWLINE_LF);
    std::uint32_t options = PCRE2_MATCH_INVALID_UTF | PCRE2_UTF;
    options |= query.regex ? PCRE2_UCP | PCRE2_MULTILINE | PCRE2_NEVER_BACKSLASH_C : PCRE2_LITERAL;
    options |= query.match_case ? 0U : PCRE2_CASELESS;
    int error = 0;
    PCRE2_SIZE offset = 0;
    CompiledCode compiled(pcre2_compile(units(query.text), query.text.size(), options, &error,
                                        &offset, context.get()));
    if (compiled == nullptr) {
        std::array<PCRE2_UCHAR, 256> message{};
        pcre2_get_error_message(error, message.data(), message.size());
        return std::unexpected(std::string(reinterpret_cast<const char*>(message.data())));
    }
    // Where the system allows no JIT, the search is only slower.
    pcre2_jit_compile(compiled.get(), PCRE2_JIT_COMPLETE);
    Pattern pattern;
    pattern.code_ = std::make_shared<const Code>(std::move(compiled));
    pattern.regex_ = query.regex;
    return pattern;
}

Matches Pattern::find_all(const Text& text, std::size_t limit, const std::stop_token& stop) const {
    std::string storage;
    Scan scan(code_->compiled.get(), contiguous(text, storage));
    Matches found;
    while (!stop.stop_requested() && scan.next()) {
        if (found.list.size() == limit) {
            found.more = true;
            break;
        }
        found.list.push_back(scan.match());
    }
    found.too_complex = scan.failed();
    return found;
}

std::expected<std::vector<Pattern::Part>, std::string> Pattern::parse(std::string_view with) const {
    std::vector<Part> parts(1);
    if (!regex_) {
        parts.back().characters = with;
        return parts;
    }
    std::uint32_t groups = 0;
    pcre2_pattern_info(code_->compiled.get(), PCRE2_INFO_CAPTURECOUNT, &groups);
    const auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
    for (std::size_t i = 0; i < with.size(); ++i) {
        const char c = with[i];
        if (c == '\\' && i + 1 < with.size()) {
            const char escaped = with[++i];
            parts.back().characters += escaped == 'n' ? '\n' : escaped == 't' ? '\t' : escaped;
            continue;
        }
        if (c != '$' || i + 1 == with.size() || (with[i + 1] != '{' && !is_digit(with[i + 1]))) {
            parts.back().characters += c;
            continue;
        }
        std::string name;
        if (with[i + 1] == '{') {
            const std::size_t close = with.find('}', i);
            if (close == std::string_view::npos) {
                return std::unexpected("missing }");
            }
            name = with.substr(i + 2, close - i - 2);
            i = close;
        } else {
            // As many digits as there are groups: $12 is group 1 and a 2 if there is no group 12.
            std::size_t number = 0;
            while (i + 1 < with.size() && is_digit(with[i + 1])) {
                const std::size_t longer =
                    (number * 10) + static_cast<std::size_t>(with[i + 1] - '0');
                if (!name.empty() && longer > groups) {
                    break;
                }
                number = longer;
                name += with[++i];
            }
        }
        std::size_t group = 0;
        const auto [end, error] = std::from_chars(name.data(), name.data() + name.size(), group);
        if (error != std::errc() || end != name.data() + name.size()) {
            const int number = pcre2_substring_number_from_name(code_->compiled.get(), units(name));
            group = number > 0 ? static_cast<std::size_t>(number) : std::size_t{groups} + 1;
        }
        if (group > groups) {
            return std::unexpected("there is no group " + name);
        }
        parts.push_back({.characters = {}, .group = group});
        parts.emplace_back();
    }
    return parts;
}

std::expected<void, std::string> Pattern::check_replacement(std::string_view with) const {
    return parse(with).transform([](const auto&) {});
}

std::optional<std::string> Pattern::replacement(const Text& text, const Match& match,
                                                std::string_view with) const {
    const auto parts = parse(with);
    if (!parts || match.end > text.size()) {
        return std::nullopt;
    }
    const auto from = [&](std::string_view subject, std::size_t start,
                          std::uint32_t options) -> std::optional<std::string> {
        Scan scan(code_->compiled.get(), subject);
        scan.start_at(match.begin - start);
        if (!scan.next(options) ||
            scan.match() != Match{.begin = match.begin - start, .end = match.end - start}) {
            return std::nullopt;
        }
        std::string result;
        for (const Part& part : *parts) {
            part.append_to(result, scan);
        }
        return result;
    };
    // The lines around the match are enough for almost all patterns.
    const std::size_t begin =
        text.line_start(text.line_of(match.begin - std::min(match.begin, window)));
    const std::size_t end = std::min(text.size(), match.end + window);
    const std::string near = text.substr(begin, end - begin);
    if (auto result = from(near, begin, end < text.size() ? PCRE2_NOTEOL : 0U)) {
        return result;
    }
    std::string storage;
    return from(contiguous(text, storage), 0, 0);
}

std::optional<Replacements> Pattern::replace_all(const Text& text, std::string_view with,
                                                 const std::stop_token& stop) const {
    const auto parts = parse(with);
    if (!parts) {
        return std::nullopt;
    }
    std::string storage;
    const std::string_view subject = contiguous(text, storage);
    Scan scan(code_->compiled.get(), subject);
    Replacements result;
    const auto content = std::make_shared<std::string>();
    struct Place {
        Match match;
        std::size_t content; // where its new text starts
    };
    std::vector<Place> places;
    while (!stop.stop_requested() && scan.next()) {
        if (places.size() == many_edits) { // put the text between the matches in the content
            std::string joined;
            for (std::size_t i = 0; i < places.size(); ++i) {
                const std::size_t next =
                    i + 1 < places.size() ? places[i + 1].content : content->size();
                if (i > 0) {
                    const std::size_t before = places[i - 1].match.end;
                    joined += subject.substr(before, places[i].match.begin - before);
                }
                joined.append(*content, places[i].content, next - places[i].content);
            }
            *content = std::move(joined);
        }
        if (places.size() >= many_edits) {
            const std::size_t before = places.back().match.end;
            *content += subject.substr(before, scan.match().begin - before);
        }
        if (places.size() <= many_edits) {
            places.push_back({.match = scan.match(), .content = content->size()});
        } else {
            places.back().match = scan.match();
        }
        for (const Part& part : *parts) {
            part.append_to(*content, scan);
        }
        ++result.count;
    }
    if (scan.failed() || stop.stop_requested()) {
        return std::nullopt;
    }
    const std::string_view all = *content;
    result.content = content;
    if (places.size() > many_edits) {
        const std::size_t begin = places.front().match.begin;
        result.edits = {
            {.offset = begin, .removed = places.back().match.end - begin, .inserted = all}};
        return result;
    }
    result.edits.reserve(places.size());
    for (std::size_t i = 0; i < places.size(); ++i) {
        const auto& [match, start] = places[i];
        const std::size_t next = i + 1 < places.size() ? places[i + 1].content : all.size();
        result.edits.push_back({.offset = match.begin,
                                .removed = match.end - match.begin,
                                .inserted = all.substr(start, next - start)});
    }
    return result;
}

} // namespace ord
