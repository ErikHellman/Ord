// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/recovery.h"

#include <gtest/gtest.h>

#include <fstream>

namespace ord {
namespace {

namespace fs = std::filesystem;

class Recovery : public testing::Test {
protected:
    void SetUp() override { fs::remove_all(folder); }
    void TearDown() override { fs::remove_all(folder); }

    fs::path folder = fs::path(testing::TempDir()) /
                      testing::UnitTest::GetInstance()->current_test_info()->name() / "copies";
    RecoveryStore store{folder};
};

TEST_F(Recovery, GivesBackTextAndPlace) {
    const RecoveryCopy copy{
        .file = "/tmp/odd\nname\\n.txt",
        .title = "",
        .format = {.encoding = Encoding::Utf16Be, .line_ending = LineEnding::CrLf, .bom = true},
        .stamp = {.device = 1, .inode = 2, .size = 3, .modified_s = -4, .modified_ns = 5},
        .caret = 4,
        .text = Text("\n\nmixed\r\nbreaks \xFF")};
    const std::string id = store.new_id();
    ASSERT_TRUE(store.write(id, copy));
    EXPECT_EQ(store.ids(), std::vector{id});

    const auto read = store.read(id);
    ASSERT_TRUE(read);
    EXPECT_EQ(read->file, copy.file);
    EXPECT_EQ(read->format, copy.format);
    EXPECT_EQ(read->stamp, copy.stamp);
    EXPECT_EQ(read->caret, copy.caret);
    EXPECT_EQ(read->text.str(), copy.text.str());

    store.remove(id);
    EXPECT_TRUE(store.ids().empty());
    EXPECT_FALSE(store.read(id));
}

TEST_F(Recovery, IsPrivate) {
    ASSERT_TRUE(store.write("a", {.text = Text("secret")}));
    EXPECT_EQ(fs::status(folder).permissions(), fs::perms::owner_all);
}

TEST_F(Recovery, ReplacesTheCopyOfADocument) {
    ASSERT_TRUE(store.write("a", {.text = Text("one")}));
    ASSERT_TRUE(store.write("a", {.text = Text("two")}));
    EXPECT_EQ(store.ids().size(), 1U);
    EXPECT_EQ(store.read("a")->text.str(), "two");
}

TEST_F(Recovery, IgnoresDamagedAndForeignFiles) {
    ASSERT_TRUE(store.write("a", {.text = Text("a long text")}));
    fs::resize_file(folder / "a.copy", fs::file_size(folder / "a.copy") - 1);
    std::ofstream(folder / "b.copy") << "something else";
    std::ofstream(folder / "note.txt") << "x";
    EXPECT_EQ(store.ids().size(), 2U);
    EXPECT_FALSE(store.read("a"));
    EXPECT_FALSE(store.read("b"));
    EXPECT_TRUE(fs::exists(folder / "a.copy"));
}

TEST_F(Recovery, TakesOnlyCopiesOfProgramsThatEnded) {
    auto other = std::make_optional<RecoveryStore>(folder);
    ASSERT_TRUE(other->write(other->new_id(), {.text = Text("theirs")}));
    ASSERT_TRUE(store.write(store.new_id(), {.text = Text("mine")}));
    EXPECT_TRUE(store.abandoned().empty());
    other.reset();
    const auto abandoned = store.abandoned();
    ASSERT_EQ(abandoned.size(), 1U);
    const auto adopted = store.adopt(abandoned.front());
    ASSERT_TRUE(adopted);
    EXPECT_EQ(store.read(*adopted)->text.str(), "theirs");
    EXPECT_FALSE(store.adopt(abandoned.front()));
    EXPECT_TRUE(RecoveryStore(folder).abandoned().empty());
}

TEST_F(Recovery, HasNoCopiesWithoutAFolder) {
    EXPECT_TRUE(store.ids().empty());
}

} // namespace
} // namespace ord
