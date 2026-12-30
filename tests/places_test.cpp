// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/places.h"

#include <gtest/gtest.h>

#include <fstream>
#include <sstream>

namespace ord {
namespace {

class PlacesTest : public testing::Test {
protected:
    void SetUp() override { std::filesystem::remove(file); }
    std::filesystem::path file = std::filesystem::path(testing::TempDir()) /
                                 testing::UnitTest::GetInstance()->current_test_info()->name();
};

TEST_F(PlacesTest, ComeBack) {
    constexpr Place place{.anchor = 3, .caret = 9, .top = 1};
    {
        Places places(file);
        EXPECT_FALSE(places.find("/secret/name"));
        places.set("/secret/name", {});
        places.set("/secret/name", place);
        EXPECT_TRUE(places.save());
    }
    Places places(file);
    EXPECT_EQ(places.find("/secret/name"), place);
    std::stringstream content;
    content << std::ifstream(file).rdbuf();
    EXPECT_FALSE(content.str().contains("name"));
}

TEST_F(PlacesTest, KeepsTheLastOnes) {
    Places places(file);
    for (std::size_t i = 0; i <= Places::most; ++i) {
        places.set("/" + std::to_string(i), {.anchor = i, .caret = i, .top = 0});
        places.set("/1", {});
    }
    EXPECT_FALSE(places.find("/0"));
    EXPECT_TRUE(places.find("/1"));
    EXPECT_EQ(places.find("/500")->caret, 500U);
}

TEST_F(PlacesTest, IgnoresDamage) {
    std::ofstream(file) << "ord-places 1\nzz 1 2 3\n\n-\n5 1\n";
    EXPECT_FALSE(Places(file).find("/a"));
    std::ofstream(file) << "something else";
    EXPECT_FALSE(Places(file).find("/a"));
}

} // namespace
} // namespace ord
