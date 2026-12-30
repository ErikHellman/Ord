// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/search.h"

#include <gtest/gtest.h>

#include <chrono>

namespace ord {
namespace {

constexpr std::size_t no_limit = 1'000'000;

std::string found(const Text& text, const SearchQuery& query) {
    std::string all;
    for (const Match& match : Pattern::compile(query)->find_all(text, no_limit).list) {
        all += '[' + text.substr(match.begin, match.end - match.begin) + ']';
    }
    return all;
}

std::string replaced(std::string_view content, const SearchQuery& query, std::string_view with) {
    TextBuffer buffer{Text(content)};
    const auto result = Pattern::compile(query)->replace_all(buffer.text(), with);
    if (!result) {
        return "(nothing)";
    }
    if (!result->edits.empty()) {
        buffer.edit(result->edits, {});
    }
    return buffer.text().str();
}

TEST(Search, FindsCharacters) {
    const Text text("Ord ord (ORD) o.d");
    EXPECT_EQ(found(text, {.text = "ord"}), "[Ord][ord][ORD]");
    EXPECT_EQ(found(text, {.text = "ord", .match_case = true}), "[ord]");
    EXPECT_EQ(found(text, {.text = "o.d"}), "[o.d]");
    EXPECT_EQ(found(text, {.text = "(ORD)"}), "[(ORD)]");
    EXPECT_EQ(found(Text("ÅNGSTRÖM ångström"), {.text = "ström"}), "[STRÖM][ström]");
    EXPECT_EQ(found(Text(), {.text = "a"}), "");
    EXPECT_EQ(found(Text("aaaa"), {.text = "aa"}), "[aa][aa]");
}

TEST(Search, FindsPatterns) {
    const Text text("one 12\ntwo 345\n");
    EXPECT_EQ(found(text, {.text = "\\d+", .regex = true}), "[12][345]");
    EXPECT_EQ(found(text, {.text = "^\\w+", .regex = true}), "[one][two]");
    EXPECT_EQ(found(text, {.text = "\\d$", .regex = true}), "[2][5]");
    EXPECT_EQ(found(text, {.text = "2\\nt", .regex = true}), "[2\nt]");
    EXPECT_EQ(found(text, {.text = "(?<=two )3", .regex = true}), "[3]");
    EXPECT_EQ(found(Text("ö å"), {.text = "\\w", .regex = true}), "[ö][å]");
    EXPECT_FALSE(Pattern::compile({.text = "(a", .regex = true}));
    EXPECT_FALSE(Pattern::compile({.text = "(a", .regex = true}).error().empty());
}

TEST(Search, FindsEmptyMatchesOnce) {
    EXPECT_EQ(found(Text("a\n\nb"), {.text = "^", .regex = true}), "[][][]");
    EXPECT_EQ(found(Text("åb"), {.text = "x*", .regex = true}), "[][][]");
    EXPECT_EQ(found(Text("baac"), {.text = "a*", .regex = true}), "[][aa][][]");
}

TEST(Search, FindsAcrossEditsAndInvalidBytes) {
    TextBuffer buffer{Text("hello world")};
    const Edit edit{.offset = 5, .removed = 1, .inserted = "-"};
    buffer.edit({&edit, 1}, {});
    EXPECT_EQ(found(buffer.text(), {.text = "o-w"}), "[o-w]");
    EXPECT_EQ(found(Text("ab\xFF\xFE"
                         "ab"),
                    {.text = "ab"}),
              "[ab][ab]");
}

TEST(Search, StopsAtTheLimit) {
    const auto pattern = Pattern::compile({.text = "a"});
    const Matches some = pattern->find_all(Text("aaaaa"), 3);
    EXPECT_EQ(some.list.size(), 3U);
    EXPECT_TRUE(some.more);
    EXPECT_FALSE(pattern->find_all(Text("aaa"), 3).more);
    std::stop_source stop;
    stop.request_stop();
    EXPECT_TRUE(pattern->find_all(Text("aaa"), 3, stop.get_token()).list.empty());
    EXPECT_FALSE(pattern->replace_all(Text("aaa"), "b", stop.get_token()));
}

TEST(Search, GivesUpOnAPatternThatNeedsTooLong) {
    const auto pattern = Pattern::compile({.text = "(a|aa)+$(?<=b)", .regex = true});
    const auto start = std::chrono::steady_clock::now();
    EXPECT_TRUE(pattern->find_all(Text(std::string(200, 'a') + "c"), no_limit).too_complex);
    EXPECT_FALSE(pattern->replace_all(Text(std::string(200, 'a') + "c"), ""));
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(20));
}

TEST(Search, Replaces) {
    EXPECT_EQ(replaced("a.b.c", {.text = "."}, "$1\\"), "a$1\\b$1\\c");
    EXPECT_EQ(replaced("a b, c d", {.text = "(\\w) (\\w)", .regex = true}, "$2$1"), "ba, dc");
    EXPECT_EQ(replaced("ab", {.text = "(a)(b)", .regex = true}, "$0-$12-${2}2"), "ab-a2-b2");
    EXPECT_EQ(replaced("k=v", {.text = "(?<key>\\w)=(?<value>\\w)", .regex = true},
                       "${value}\\t${key}\\$\\n"),
              "v\tk$\n");
    EXPECT_EQ(replaced("a\nb", {.text = "^", .regex = true}, "> "), "> a\n> b");
    EXPECT_EQ(replaced("price $", {.text = "price", .regex = true}, "$"), "$ $");
    EXPECT_EQ(replaced("xax", {.text = "(b)?a", .regex = true}, "[$1]"), "x[]x");
    EXPECT_EQ(replaced("abc", {.text = "x"}, "y"), "abc");
}

TEST(Search, KnowsMissingGroups) {
    const auto pattern = Pattern::compile({.text = "(a)", .regex = true});
    EXPECT_TRUE(pattern->check_replacement("$1 ${1} $$ \\"));
    EXPECT_FALSE(pattern->check_replacement("$2"));
    EXPECT_FALSE(pattern->check_replacement("${name}"));
    EXPECT_FALSE(pattern->check_replacement("${1"));
    EXPECT_FALSE(pattern->check_replacement("$99999999999999999999999"));
    EXPECT_TRUE(Pattern::compile({.text = "a"})->check_replacement("$2"));
}

TEST(Search, ReplacesOneMatch) {
    const Text text("one two\nthree");
    const auto words = Pattern::compile({.text = "(\\w)(\\w*)", .regex = true});
    EXPECT_EQ(words->replacement(text, {.begin = 4, .end = 7}, "$2$1"), "wot");
    EXPECT_FALSE(words->replacement(text, {.begin = 4, .end = 6}, "x"));
    const auto last = Pattern::compile({.text = "(?<=\\n)\\w+$", .regex = true});
    EXPECT_EQ(last->replacement(text, {.begin = 8, .end = 13}, "$0!"), "three!");
    // The start of the match is far away from what it looks at.
    const Text far("x" + std::string(20'000, '-') + "y");
    const auto distant = Pattern::compile({.text = "x(?=-+y)", .regex = true});
    EXPECT_EQ(distant->replacement(far, {.begin = 0, .end = 1}, "z"), "z");
}

TEST(Search, ReplacesVeryManyMatchesWithOneEdit) {
    for (const std::size_t count : {9'999U, 10'000U, 10'001U, 25'000U}) {
        std::string before = "<";
        std::string after = "<";
        for (std::size_t i = 0; i < count; ++i) {
            before += "ab,";
            after += "[ab]" + std::string(",");
        }
        EXPECT_EQ(replaced(before + ">", {.text = "ab", .regex = true}, "[$0]"), after + ">")
            << count;
    }
    std::string many;
    for (int i = 0; i < 25'000; ++i) {
        many += "ab,";
    }
    const auto result = Pattern::compile({.text = "ab"})->replace_all(Text(many), "c");
    EXPECT_EQ(result->edits.size(), 1U);
    EXPECT_EQ(result->count, 25'000U);
}

} // namespace
} // namespace ord
