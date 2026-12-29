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
