// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/text.h"

#include <gtest/gtest.h>

using ord::Text;

TEST(Text, EmptyTextHasOneLine) {
    const Text text;
    EXPECT_EQ(text.size(), 0U);
    EXPECT_EQ(text.line_count(), 1U);
    EXPECT_EQ(text.line_start(0), 0U);
    EXPECT_EQ(text.line_end(0), 0U);
    EXPECT_EQ(text.line_of(0), 0U);
    EXPECT_EQ(text.str(), "");
    EXPECT_TRUE(text.run_at(0).empty());
}

TEST(Text, FindsLines) {
    const Text text("ab\n\ncde\n");
    EXPECT_EQ(text.line_count(), 4U);
    EXPECT_EQ(text.line_start(1), 3U);
    EXPECT_EQ(text.line_start(2), 4U);
    EXPECT_EQ(text.line_start(3), 8U);
    EXPECT_EQ(text.line_end(0), 2U);
    EXPECT_EQ(text.line_end(1), 3U);
    EXPECT_EQ(text.line_end(3), 8U);
    EXPECT_EQ(text.line_of(2), 0U); // the newline belongs to its line
    EXPECT_EQ(text.line_of(3), 1U);
    EXPECT_EQ(text.line_of(8), 3U);
}

TEST(Text, LineEndExcludesCarriageReturn) {
    const Text text("ab\r\n\r\nc\r");
    EXPECT_EQ(text.line_end(0), 2U);
    EXPECT_EQ(text.line_end(1), 4U);
    EXPECT_EQ(text.line_end(2), text.size()); // no line break follows
}

TEST(Text, SplitsLargeContentIntoBoundedPieces) {
    std::string content;
    while (content.size() < Text::max_piece * 5) {
        content += "line " + std::to_string(content.size()) + "\n";
    }
    const Text text(content);
    EXPECT_TRUE(text.valid());
    EXPECT_EQ(text.str(), content);
    const std::size_t across = Text::max_piece - 3;
    EXPECT_EQ(text.substr(across, 10), content.substr(across, 10));
    EXPECT_EQ(text.substr(content.size() - 2, 99), content.substr(content.size() - 2));
}

TEST(CommonParts, FindsStartAndEnd) {
    const auto parts = [](std::string_view a, std::string_view b) {
        const ord::CommonParts same = ord::common_parts(Text(a), Text(b));
        return std::pair(same.prefix, same.suffix);
    };
    using Parts = std::pair<std::size_t, std::size_t>;
    EXPECT_EQ(parts("", "abc"), Parts(0, 0));
    EXPECT_EQ(parts("same", "same"), Parts(4, 0));
    EXPECT_EQ(parts("one two three", "one 2 three"), Parts(4, 6));
    EXPECT_EQ(parts("aaa", "aaaaa"), Parts(3, 0));
    EXPECT_EQ(parts("x\u00E9", "x\u00E8"), Parts(1, 0)); // the same first byte
    EXPECT_EQ(parts("\u00E9y", "\u0129y"), Parts(0, 1)); // the same last byte
    const std::string large(100'000, 'x');
    EXPECT_EQ(parts(large + "1" + large, large + "2" + large), Parts(100'000, 100'000));
}
