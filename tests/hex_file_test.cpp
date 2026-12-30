// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/hex_file.h"

#include <gtest/gtest.h>

#include <fstream>
#include <sstream>
#include <sys/stat.h>

namespace fs = std::filesystem;
using namespace ord;
using namespace std::string_literals;

namespace {

class Hex : public testing::Test {
protected:
    void SetUp() override {
        file = fs::path(testing::TempDir()) /
               (std::string("ord_hex_") +
                testing::UnitTest::GetInstance()->current_test_info()->name());
    }
    void TearDown() override { fs::remove(file); }
    HexFile open(std::string_view content) const {
        std::ofstream(file, std::ios::binary) << content;
        auto hex = HexFile::open(file);
        EXPECT_TRUE(hex.has_value());
        return std::move(*hex);
    }
    std::string onDisk() const {
        std::ostringstream all;
        all << std::ifstream(file, std::ios::binary).rdbuf();
        return all.str();
    }
    fs::path file;
};

} // namespace

TEST_F(Hex, ReadsAnyPart) {
    const HexFile hex = open("ab\0\xFFz"s);
    EXPECT_EQ(hex.size(), 5U);
    EXPECT_EQ(hex.read(0, 100), "ab\0\xFFz"s);
    EXPECT_EQ(hex.read(2, 2), "\0\xFF"s);
    EXPECT_EQ(hex.read(5, 1), "");
    EXPECT_EQ(hex.read(UINT64_MAX, 1), "");
    EXPECT_FALSE(HexFile::open(fs::path(testing::TempDir())).has_value());
    EXPECT_FALSE(HexFile::open(file.string() + ".no").has_value());
}

TEST_F(Hex, KeepsTheLengthAndTakesChangesBack) {
    HexFile hex = open("abcdef");
    const HexFile before = hex; // a snapshot
    hex.replace(4, "XYZ");      // one byte too many
    EXPECT_EQ(hex.read(0, 10), "abcdXY");
    EXPECT_TRUE(hex.is_changed(4));
    EXPECT_FALSE(hex.is_changed(3));
    EXPECT_EQ(before.read(0, 10), "abcdef");
    EXPECT_EQ(hex.undo(), 4U);
    EXPECT_FALSE(hex.is_modified());
    EXPECT_EQ(hex.redo(), 4U);
    EXPECT_EQ(hex.read(0, 10), "abcdXY");
    hex.replace(4, "ef"); // as it was in the file
    EXPECT_FALSE(hex.is_modified());
    EXPECT_FALSE(hex.can_redo());
    EXPECT_FALSE(hex.redo().has_value());
}

TEST_F(Hex, ARunOfTypingIsOneStep) {
    HexFile hex = open("abcdef");
    hex.replace(1, "\x10");
    hex.replace(1, "\x12", false); // the second digit
    hex.replace(2, "\x30", false);
    hex.replace(5, "!", false); // not beside it
    EXPECT_EQ(hex.read(0, 6), "a\x12\x30"
                              "de!");
    hex.undo();
    EXPECT_EQ(hex.read(0, 6), "a\x12\x30"
                              "def");
    hex.undo();
    EXPECT_EQ(hex.read(0, 6), "abcdef");
    hex.redo();
    EXPECT_EQ(hex.read(0, 6), "a\x12\x30"
                              "def");
}

TEST_F(Hex, FindsBytesInBothDirections) {
    // Over the border of two parts
    HexFile hex =
        open(std::string((1024 * 1024) - 1, '.') + "Needle" + std::string(50, '.') + "needle");
    const std::uint64_t first = (1024 * 1024) - 1;
    const std::uint64_t second = first + 56;
    EXPECT_EQ(hex.find({.bytes = "Needle"}, 0, true), first);
    EXPECT_EQ(hex.find({.bytes = "needle", .match_case = false}, 0, true), first);
    EXPECT_EQ(hex.find({.bytes = "needle"}, 0, true), second);
    EXPECT_EQ(hex.find({.bytes = "needle", .match_case = false}, first + 1, true), second);
    EXPECT_EQ(hex.find({.bytes = "needle", .match_case = false}, second + 1, true), first);
    EXPECT_EQ(hex.find({.bytes = "needle", .match_case = false}, second, false), first);
    EXPECT_EQ(hex.find({.bytes = "needle", .match_case = false}, first, false), second);
    EXPECT_FALSE(hex.find({.bytes = "none"}, 0, true).has_value());
    EXPECT_FALSE(hex.find({.bytes = ""}, 0, true).has_value());
    hex.replace(3, "none"); // a change that is not saved
    EXPECT_EQ(hex.find({.bytes = "none"}, 0, true), 3U);
}

TEST_F(Hex, SavesInOneStep) {
    HexFile hex = open("abc\0def"s);
    fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write);
    hex.replace(3, "-");
    const auto stamp = hex.save(file, hex.stamp());
    ASSERT_TRUE(stamp.has_value());
    EXPECT_EQ(onDisk(), "abc-def");
    EXPECT_EQ(fs::status(file).permissions(), fs::perms::owner_read | fs::perms::owner_write);
    // The file is not the one that was opened any more.
    const auto again = hex.save(file, hex.stamp());
    ASSERT_FALSE(again.has_value());
    EXPECT_EQ(again.error().kind, SaveError::Kind::ChangedOnDisk);
}

TEST_F(Hex, SavesAFileWithTwoNamesInPlace) {
    HexFile hex = open("abcdef");
    const fs::path other = file.string() + ".other";
    fs::remove(other);
    fs::create_hard_link(file, other);
    hex.replace(0, "X");
    EXPECT_TRUE(hex.save(file).has_value());
    EXPECT_EQ(onDisk(), "Xbcdef");
    EXPECT_EQ(fs::hard_link_count(file), 2U);
    fs::remove(other);
}

TEST_F(Hex, DoesNotSaveIfTheFileBecameShorter) {
    HexFile hex = open("abcdef");
    hex.replace(0, "X");
    fs::resize_file(file, 2);
    EXPECT_EQ(hex.read(0, 6), "Xb");
    EXPECT_FALSE(hex.save(file).has_value());
    EXPECT_EQ(onDisk(), "ab");
}

TEST(HexText, ReadsWhatTheUserTypes) {
    EXPECT_EQ(parse_hex_bytes("FF D8 ff"), "\xFF\xD8\xFF");
    EXPECT_EQ(parse_hex_bytes(" 0xffd8, 00 "), "\xFF\xD8\0"s);
    EXPECT_FALSE(parse_hex_bytes("FFF").has_value());
    EXPECT_FALSE(parse_hex_bytes("xy").has_value());
    EXPECT_FALSE(parse_hex_bytes("0x").has_value());
    EXPECT_FALSE(parse_hex_bytes("  ").has_value());
    EXPECT_EQ(parse_offset("256"), 256U);
    EXPECT_EQ(parse_offset(" 0x1F "), 31U);
    EXPECT_EQ(parse_offset("1fh"), 31U);
    EXPECT_FALSE(parse_offset("1f").has_value());
    EXPECT_FALSE(parse_offset("0x").has_value());
    EXPECT_FALSE(parse_offset("-1").has_value());
    EXPECT_FALSE(parse_offset("99999999999999999999").has_value());
    EXPECT_EQ(hex_text("\xFF\0a"s), "FF 00 61");
    EXPECT_EQ(printable_text("a\n\x7F~\xC3"), "a..~.");
}
