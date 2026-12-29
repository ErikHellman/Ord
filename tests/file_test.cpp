// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/file.h"

#include <gtest/gtest.h>

#include <fstream>

namespace {

class LoadFile : public testing::Test {
protected:
    void SetUp() override {
        const auto* info = testing::UnitTest::GetInstance()->current_test_info();
        path = std::filesystem::path(testing::TempDir()) / (std::string("ord_") + info->name());
    }
    void TearDown() override { std::filesystem::remove(path); }

    std::filesystem::path path;
};

} // namespace

TEST_F(LoadFile, ReadsBytesUnchanged) {
    std::string content = "a\r\n\xFF";
    content.push_back('\0');
    content.append(200'000, 'z');
    std::ofstream(path, std::ios::binary) << content;
    const auto text = ord::load_file(path);
    ASSERT_TRUE(text);
    EXPECT_EQ(text->str(), content);
}

TEST_F(LoadFile, ReadsEmptyFile) {
    std::ofstream{path};
    const auto text = ord::load_file(path);
    ASSERT_TRUE(text);
    EXPECT_TRUE(text->empty());
}

TEST_F(LoadFile, ReadsFileWithoutSize) {
    const auto text = ord::load_file("/proc/self/status");
    ASSERT_TRUE(text);
    EXPECT_GT(text->line_count(), 10U);
}

TEST_F(LoadFile, ReportsErrors) {
    EXPECT_EQ(ord::load_file(path).error(), std::errc::no_such_file_or_directory);
    EXPECT_EQ(ord::load_file(testing::TempDir()).error(), std::errc::is_a_directory);
}
