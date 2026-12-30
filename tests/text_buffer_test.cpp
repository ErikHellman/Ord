// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/text_buffer.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <random>
#include <thread>

using ord::Change;
using ord::Text;
using ord::TextBuffer;

TEST(TextBuffer, InsertsErasesAndReplaces) {
    TextBuffer buffer(Text("hello world"));
    buffer.insert(5, ",");
    buffer.replace(7, 5, "Ord");
    buffer.erase(0, 1);
    buffer.insert(0, "H");
    EXPECT_EQ(buffer.text().str(), "Hello, Ord");
    buffer.insert(999, "!");
    buffer.erase(9, 999);
    EXPECT_EQ(buffer.text().str(), "Hello, Or");
    EXPECT_TRUE(buffer.text().valid());
}

TEST(TextBuffer, SnapshotDoesNotChange) {
    TextBuffer buffer(Text("one\n"));
    buffer.insert(4, "two");
    const Text snapshot = buffer.snapshot();
    buffer.insert(7, " three"); // continues the same piece and chunk
    buffer.erase(0, 4);
    EXPECT_EQ(snapshot.str(), "one\ntwo");
    EXPECT_EQ(buffer.text().str(), "two three");
}

TEST(TextBuffer, UndoesAndRedoes) {
    TextBuffer buffer(Text("base"));
    EXPECT_FALSE(buffer.undo());
    buffer.insert(4, "!");
    buffer.seal_undo_step();
    buffer.replace(0, 2, "vXY");
    EXPECT_EQ(buffer.text().str(), "vXYse!");
    EXPECT_EQ(buffer.undo()->change, (Change{.offset = 0, .removed = 3, .inserted = 2}));
    EXPECT_EQ(buffer.text().str(), "base!");
    buffer.undo();
    EXPECT_EQ(buffer.text().str(), "base");
    EXPECT_FALSE(buffer.can_undo());
    buffer.redo();
    EXPECT_EQ(buffer.redo()->change, (Change{.offset = 0, .removed = 2, .inserted = 3}));
    EXPECT_EQ(buffer.text().str(), "vXYse!");
    EXPECT_FALSE(buffer.redo());

    buffer.undo();
    buffer.insert(0, "new"); // drops the step that could be redone
    EXPECT_FALSE(buffer.can_redo());
}

TEST(TextBuffer, GroupsTypingAndDeletesIntoSteps) {
    TextBuffer buffer;
    for (const char* key : {"a", "b", "c"}) {
        buffer.insert(buffer.text().size(), key);
    }
    buffer.insert(3, "\n"); // a new line is a step of its own
    buffer.insert(4, "d");
    buffer.erase(4, 1);
    buffer.erase(3, 1); // backspace joins the previous backspace
    EXPECT_EQ(buffer.text().str(), "abc");
    buffer.undo();
    EXPECT_EQ(buffer.text().str(), "abc\nd");
    buffer.undo();
    EXPECT_EQ(buffer.text().str(), "abc");
    buffer.undo();
    EXPECT_EQ(buffer.text().str(), "");

    buffer.insert(0, "x");
    buffer.seal_undo_step();
    buffer.insert(1, "y");
    buffer.undo();
    EXPECT_EQ(buffer.text().str(), "x");
}

TEST(TextBuffer, EditsSeveralPlacesAsOneStep) {
    TextBuffer buffer(Text("a1 a2 a3"));
    const ord::Selections before{{.anchor = 0, .caret = 1}, {.anchor = 7, .caret = 6}};
    const std::array edits{ord::Edit{.offset = 0, .removed = 1, .inserted = "bcd"},
                           ord::Edit{.offset = 6, .removed = 1, .inserted = ""}};
    EXPECT_EQ(buffer.edit(edits, before), (Change{.offset = 0, .removed = 7, .inserted = 8}));
    EXPECT_EQ(buffer.text().str(), "bcd1 a2 3");
    const auto undone = buffer.undo();
    EXPECT_EQ(buffer.text().str(), "a1 a2 a3");
    EXPECT_EQ(undone->selections, before);
    const auto redone = buffer.redo();
    EXPECT_EQ(buffer.text().str(), "bcd1 a2 3");
    EXPECT_EQ(redone->selections,
              (ord::Selections{{.anchor = 3, .caret = 3}, {.anchor = 8, .caret = 8}}));
}

TEST(TextBuffer, GroupsTypingAtSeveralPlaces) {
    TextBuffer buffer(Text("x\ny\n"));
    const auto type = [&](std::size_t first, std::size_t second) {
        const std::array edits{ord::Edit{.offset = first, .inserted = "a"},
                               ord::Edit{.offset = second, .inserted = "a"}};
        buffer.edit(edits);
    };
    type(0, 2);
    type(1, 4);
    EXPECT_EQ(buffer.text().str(), "aax\naay\n");
    type(0, 4); // another place
    EXPECT_EQ(buffer.undo()->change, (Change{.offset = 0, .removed = 6, .inserted = 4}));
    EXPECT_EQ(buffer.text().str(), "aax\naay\n");
    EXPECT_EQ(buffer.undo()->change, (Change{.offset = 0, .removed = 6, .inserted = 2}));
    EXPECT_EQ(buffer.text().str(), "x\ny\n");
    EXPECT_FALSE(buffer.can_undo());
}

TEST(TextBuffer, KnowsAnUneditedCopy) {
    TextBuffer buffer(Text("text"));
    const Text saved = buffer.snapshot();
    buffer.insert(0, "a");
    EXPECT_FALSE(buffer.text().same_as(saved));
    buffer.undo();
    EXPECT_TRUE(buffer.text().same_as(saved));
}

TEST(TextBuffer, MovesOffsets) {
    const Change change{.offset = 5, .removed = 3, .inserted = 10};
    EXPECT_EQ(ord::moved(5, change), 5U);
    EXPECT_EQ(ord::moved(6, change), 15U);
    EXPECT_EQ(ord::moved(8, change), 15U);
    EXPECT_EQ(ord::moved(9, change), 16U);
}

TEST(TextBuffer, InsertsMoreThanOneChunk) {
    TextBuffer buffer(Text("[]"));
    const std::string large(Text::max_piece * 3 + 17, 'x');
    buffer.insert(1, large);
    EXPECT_EQ(buffer.text().str(), "[" + large + "]");
    EXPECT_TRUE(buffer.text().valid());
}

namespace {

void expect_same(const Text& text, const std::string& expected) {
    ASSERT_TRUE(text.valid());
    ASSERT_EQ(text.str(), expected);
    std::size_t line = 0;
    std::size_t start = 0;
    while (true) {
        ASSERT_EQ(text.line_start(line), start);
        ASSERT_EQ(text.line_of(start), line);
        const std::size_t newline = expected.find('\n', start);
        if (newline == std::string::npos) {
            break;
        }
        ASSERT_EQ(text.line_of(newline), line);
        start = newline + 1;
        ++line;
    }
    ASSERT_EQ(text.line_count(), line + 1);
}

} // namespace

class RandomEdits : public testing::TestWithParam<unsigned> {};

TEST_P(RandomEdits, MatchPlainString) {
    std::mt19937 random(GetParam());
    const auto below = [&](std::size_t limit) {
        return std::uniform_int_distribution<std::size_t>(0, limit)(random);
    };
    const auto content = [&](std::size_t length) {
        std::string out;
        std::ranges::generate_n(std::back_inserter(out), static_cast<std::ptrdiff_t>(length),
                                [&] { return "ab\n\r\xC3\xA5"[below(5)]; });
        return out;
    };

    std::string expected = content(below(100'000));
    TextBuffer buffer{Text(expected)};
    std::vector<std::string> history{expected};
    std::vector<std::pair<Text, std::string>> snapshots;

    for (int step = 0; step < 1500; ++step) {
        const std::size_t action = below(9);
        if (action == 0 && history.size() > 1) {
            ASSERT_TRUE(buffer.undo());
            const std::string undone = expected;
            history.pop_back();
            expected = history.back();
            ASSERT_EQ(buffer.text().str(), expected);
            if (below(1) == 0) {
                ASSERT_TRUE(buffer.redo());
                expected = undone;
                history.push_back(expected);
            }
        } else {
            const std::size_t offset = below(expected.size());
            const std::size_t removed =
                action < 5 ? std::min(below(60), expected.size() - offset) : 0;
            const std::string added = action > 3 ? content(below(50)) : "";
            if (removed == 0 && added.empty()) {
                continue;
            }
            buffer.seal_undo_step();
            buffer.replace(offset, removed, added);
            expected.replace(offset, removed, added);
            history.push_back(expected);
        }
        ASSERT_EQ(buffer.text().size(), expected.size());
        if (step % 100 == 0) {
            expect_same(buffer.text(), expected);
            snapshots.emplace_back(buffer.snapshot(), expected);
        }
    }
    expect_same(buffer.text(), expected);
    for (const auto& [snapshot, at_that_time] : snapshots) {
        ASSERT_EQ(snapshot.str(), at_that_time);
    }
}

INSTANTIATE_TEST_SUITE_P(Seeds, RandomEdits, testing::Range(0U, 8U));

// Meaningful with the thread sanitizer.
TEST(TextBuffer, SnapshotsCanBeReadWhileTyping) {
    TextBuffer buffer(Text("start\n"));
    for (int round = 0; round < 50; ++round) {
        buffer.insert(buffer.text().size(), "x");
        const Text snapshot = buffer.snapshot();
        const std::string expected = snapshot.str();
        std::string seen;
        std::jthread reader([&seen, snapshot] { seen = snapshot.str(); });
        for (int key = 0; key < 50; ++key) {
            buffer.insert(buffer.text().size(), "y");
        }
        reader.join();
        ASSERT_EQ(seen, expected);
    }
}

TEST(TextBuffer, MergesChanges) {
    std::mt19937 random(9);
    for (int round = 0; round < 500; ++round) {
        TextBuffer buffer(Text("0123456789abcdefghij"));
        const std::string old = buffer.text().str();
        std::optional<Change> all;
        for (int i = 0; i < 4; ++i) {
            const std::size_t size = buffer.text().size();
            const std::size_t at = random() % (size + 1);
            const ord::Edit edit{.offset = at,
                                 .removed = std::min<std::size_t>(random() % 5, size - at),
                                 .inserted = std::string_view("XYZ").substr(random() % 4)};
            const Change change = buffer.edit({&edit, 1});
            all = all ? ord::merged(*all, change) : change;
        }
        const std::string now = buffer.text().str();
        ASSERT_EQ(old.size() - all->removed + all->inserted, now.size());
        EXPECT_EQ(old.substr(0, all->offset), now.substr(0, all->offset));
        EXPECT_EQ(old.substr(all->offset + all->removed), now.substr(all->offset + all->inserted));
    }
}
