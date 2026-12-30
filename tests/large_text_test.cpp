// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/large_text.h"

#include <gtest/gtest.h>

#include <fstream>
#include <random>

namespace fs = std::filesystem;
using namespace ord;

namespace {

class Large : public testing::Test {
protected:
    void SetUp() override {
        file = fs::path(testing::TempDir()) /
               (std::string("ord_large_") +
                testing::UnitTest::GetInstance()->current_test_info()->name());
    }
    void TearDown() override { fs::remove(file); }

    void put(std::string_view content, bool append = false) const {
        std::ofstream(file, std::ios::binary | (append ? std::ios::app : std::ios::trunc))
            << content;
    }
    std::unique_ptr<LargeText> open(std::string_view content) const {
        put(content);
        auto text = LargeText::open(file);
        EXPECT_TRUE(text.has_value());
        return std::move(*text);
    }
    static void count(LargeText& text) {
        text.count({}, [](std::uint64_t) {});
        EXPECT_EQ(text.counted(), text.size());
    }

    fs::path file;
};

} // namespace

TEST_F(Large, ReadsLines) {
    const auto text = open("one\r\ntwo\n\nlast");
    EXPECT_EQ(text->line(0).text, "one");
    EXPECT_EQ(text->line(0).next, 5U);
    EXPECT_EQ(text->line(5).text, "two");
    EXPECT_EQ(text->line(9).text, "");
    EXPECT_EQ(text->line(10).text, "last");
    EXPECT_FALSE(text->line(10).next.has_value());
    EXPECT_EQ(text->line_start(7), 5U);
    EXPECT_EQ(text->line_start(9), 9U);
    EXPECT_EQ(text->line_before(5), 0U);
    EXPECT_FALSE(text->line_before(0).has_value());
}

TEST_F(Large, CutsALongLineAtACharacter) {
    const auto text = open("é" + std::string(20'000, 'a') + "\nx" + std::string(9'998, 'b') + "éé");
    EXPECT_TRUE(text->line(0).cut);
    EXPECT_EQ(text->line(0).text.size(), LargeText::longest_line);
    EXPECT_EQ(text->line(0).next, 20'003U);
    const auto second = text->line(20'003);
    EXPECT_TRUE(second.cut);
    EXPECT_EQ(second.text.size(), 9'999U);
}

TEST_F(Large, CountsLikeASimpleReader) {
    std::mt19937 random(1); // NOLINT: the same each time
    std::string content;
    std::vector<std::uint64_t> starts{0};
    while (content.size() < 20'000'000) {
        content.append(random() % 300, 'x');
        content += '\n';
        starts.push_back(content.size());
    }
    const auto text = open(content);
    EXPECT_FALSE(text->number_of(content.size()).has_value());
    count(*text);
    EXPECT_EQ(text->line_breaks(), starts.size() - 1);
    for (int i = 0; i < 300; ++i) {
        const std::size_t line = random() % starts.size();
        EXPECT_EQ(text->line_at(line), starts[line]);
        EXPECT_EQ(text->number_of(starts[line]), line);
        EXPECT_EQ(text->line_start(starts[line]), starts[line]);
    }
    EXPECT_FALSE(text->line_at(starts.size()).has_value());
}

TEST_F(Large, FindsTheEndsOfAHugeLine) {
    const std::string huge(40'000'000, 'x');
    const auto text = open("a\n" + huge + "\nb\n");
    EXPECT_FALSE(text->line(2).next.has_value()); // not without the count
    count(*text);
    EXPECT_EQ(text->line(2).next, huge.size() + 3);
    EXPECT_EQ(text->line_start(huge.size()), 2U);
    EXPECT_EQ(text->line_at(2), huge.size() + 3);
}

TEST_F(Large, FollowsAFileThatGrows) {
    const auto text = open("a\nb");
    count(*text);
    EXPECT_EQ(text->look(file), LargeText::Growth::None);
    put("c\nd\n", true);
    EXPECT_EQ(text->look(file), LargeText::Growth::Longer);
    EXPECT_EQ(text->line(2).text, "bc");
    count(*text);
    EXPECT_EQ(text->line_breaks(), 3U);
    EXPECT_EQ(text->line_at(2), 5U);
    put("x");
    EXPECT_EQ(text->look(file), LargeText::Growth::New);
}

TEST_F(Large, SeesThatALogRotates) {
    const auto text = open("a\nb");
    const fs::path old = file.string() + ".1";
    fs::rename(file, old);
    EXPECT_EQ(text->look(file), LargeText::Growth::None); // no new one yet
    put("c\n");
    EXPECT_EQ(text->look(file), LargeText::Growth::New);
    fs::remove(old);
}

TEST_F(Large, FindsOnAllCoresInOrder) {
    std::string content;
    std::vector<std::uint64_t> wanted;
    for (int i = 0; content.size() < 60'000'000; ++i) {
        content += "line " + std::to_string(i) + " with some text that is long enough\n";
        if (i % 1000 == 0) {
            wanted.push_back(content.size());
            content += "NEEDLE needle\n";
        }
    }
    const auto text = open(content);
    const auto pattern = Pattern::compile({.text = "needle"});
    ASSERT_TRUE(pattern.has_value());
    LargeText::Found all;
    text->find(*pattern, 0, 1'000'000, {}, [&](LargeText::Found part) {
        all.matches.insert(all.matches.end(), part.matches.begin(), part.matches.end());
        all.lines.insert(all.lines.end(), part.lines.begin(), part.lines.end());
        all.searched = part.searched;
        return true;
    });
    EXPECT_EQ(all.lines, wanted);
    ASSERT_EQ(all.matches.size(), 2 * wanted.size());
    EXPECT_EQ(all.matches[1].begin, wanted[0] + 7);
    EXPECT_EQ(all.searched, content.size());
    std::size_t few = 0;
    text->find(*pattern, 0, 10, {}, [&](const LargeText::Found& part) {
        few += part.matches.size();
        EXPECT_TRUE(part.more);
        return true;
    });
    EXPECT_EQ(few, 10U);
}

TEST_F(Large, KnowsWhatIsNoText) {
    EXPECT_TRUE(open("text")->is_text());
    EXPECT_FALSE(open(std::string("a\0b\0", 4))->is_text());
    EXPECT_FALSE(LargeText::open(testing::TempDir()).has_value());
}
