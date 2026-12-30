// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/line_diff.h"

#include <gtest/gtest.h>

#include <random>
#include <sstream>

using namespace ord;

namespace {

std::string show(const std::string& before, const std::string& now) {
    std::ostringstream out;
    for (const LineChange& change : diff_lines(Text(before), Text(now))) {
        out << change.old_begin << '-' << change.old_end << '>' << change.begin << '-' << change.end
            << ' ';
    }
    return out.str();
}

std::vector<std::string> lines_of(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        lines.push_back(line);
    }
    return lines;
}

} // namespace

TEST(LineDiff, FindsAddedChangedAndDeletedLines) {
    EXPECT_EQ(show("a\nb\nc\n", "a\nb\nc\n"), "");
    EXPECT_EQ(show("a\nc\n", "a\nb\nc\n"), "1-1>1-2 ");
    EXPECT_EQ(show("a\nb\nc\n", "a\nx\nc\n"), "1-2>1-2 ");
    EXPECT_EQ(show("a\nb\nc\n", "a\nc\n"), "1-2>1-1 ");
    EXPECT_EQ(show("", "a\nb\n"), "0-0>0-2 ");
    EXPECT_EQ(show("a\nb\n", ""), "0-2>0-0 ");
    EXPECT_EQ(show("a\nb\nc\nd\ne\n", "x\nb\nc\nd\ny\n"), "0-1>0-1 4-5>4-5 ");
    EXPECT_EQ(show("aa\nab\n", "aa\naab\n"), "1-2>1-2 ");
}

TEST(LineDiff, KindsOfLineBreaksDoNotMatter) {
    EXPECT_EQ(show("a\nb\nc\n", "a\r\nb\r\nc\r\n"), "");
    EXPECT_EQ(show("a\nb", "a\nb\n"), "");
}

TEST(LineDiff, KeepsBlocksThatRepeat) {
    EXPECT_EQ(show("f {\n}\n", "f {\n}\nf {\n}\n"), "2-2>2-4 ");
    EXPECT_EQ(show("a\na\na\n", "a\na\n"), "2-3>2-2 ");
}

TEST(LineDiff, GivesTheNewTextFromTheOldOne) {
    std::mt19937 random(7);
    for (int round = 0; round < 2'000; ++round) {
        const auto make = [&random] {
            std::string text;
            for (auto i = random() % 12; i > 0; --i) {
                text += static_cast<char>('a' + (random() % 4));
                text += '\n';
            }
            return text;
        };
        const std::string before = make();
        const std::string now = make();
        const auto old_lines = lines_of(before);
        const auto new_lines = lines_of(now);
        std::vector<std::string> made;
        std::size_t at = 0;
        for (const LineChange& change : diff_lines(Text(before), Text(now))) {
            while (at < change.old_begin) {
                made.push_back(old_lines.at(at++));
            }
            ASSERT_EQ(made.size(), change.begin);
            for (std::size_t i = change.begin; i < change.end; ++i) {
                made.push_back(new_lines.at(i));
            }
            at = change.old_end;
        }
        while (at < old_lines.size()) {
            made.push_back(old_lines.at(at++));
        }
        ASSERT_EQ(made, new_lines) << before << "->\n" << now;
    }
}

TEST(LineDiff, TwoOtherTextsAreOneChange) {
    std::string before;
    std::string now;
    for (int i = 0; i < 20'000; ++i) {
        before += "old " + std::to_string(i) + "\n";
        now += "new " + std::to_string(i) + "\n";
    }
    EXPECT_EQ(show(before, now), "0-20000>0-20000 ");
}

TEST(LineDiff, ChangesMoveWithTheText) {
    std::vector<LineChange> changes{{.old_begin = 1, .old_end = 2, .begin = 1, .end = 2},
                                    {.old_begin = 5, .old_end = 5, .begin = 5, .end = 8}};
    move_changes(changes, 3, 2);
    EXPECT_EQ(changes[0].begin, 1U);
    EXPECT_EQ(changes[1].begin, 7U);
    EXPECT_EQ(changes[1].end, 10U);
    move_changes(changes, 3, -9);
    EXPECT_EQ(changes[1].begin, 3U);
    EXPECT_EQ(changes[1].end, 3U);
}
