// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/session.h"

#include <gtest/gtest.h>

#include <fstream>

using namespace ord;

TEST(Session, ComesBackAsItWas) {
    const Session session{.windows = {{.folder = "/home/a", .files = {}},
                                      {.folder = {},
                                       .files = {"/a b", "/c\n1:", "/d"},
                                       .current = 2,
                                       .beside = 0,
                                       .beside_is_left = true,
                                       .split = 0.25,
                                       .width = 960,
                                       .height = 680,
                                       .maximized = true}}};
    EXPECT_EQ(Session::decode(session.encode()), session);
    EXPECT_EQ(Session::decode(Session().encode()), Session());
}

TEST(Session, RefusesADamagedFile) {
    const Session session{.windows = {{.folder = "/x", .files = {"/a", "/b"}, .current = 1}}};
    const std::string bytes = session.encode();
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        EXPECT_FALSE(Session::decode(bytes.substr(0, size)));
    }
    Session wrong = session;
    wrong.windows[0].current = 2;
    EXPECT_FALSE(Session::decode(wrong.encode()));
    wrong = session;
    wrong.windows[0].beside = 1; // the same as the current one
    EXPECT_FALSE(Session::decode(wrong.encode()));
    wrong = session;
    wrong.windows[0].files[0] = "relative";
    EXPECT_FALSE(Session::decode(wrong.encode()));
}

TEST(OpenFolders, KeepsTheLastFifty) {
    const auto file = std::filesystem::path(testing::TempDir()) / "ord_open_folders" / "folders";
    std::filesystem::remove_all(file.parent_path());
    {
        OpenFolders folders(file);
        for (int i = 0; i < 52; ++i) {
            folders.set("/r" + std::to_string(i), {"a", "a/b"});
        }
        folders.set("/many", std::vector<std::string>(200, "x"));
        EXPECT_TRUE(folders.save());
    }
    OpenFolders again(file);
    EXPECT_TRUE(again.find("/r2").empty());
    EXPECT_EQ(again.find("/r3"), (std::vector<std::string>{"a", "a/b"}));
    EXPECT_EQ(again.find("/many").size(), OpenFolders::most_in_one);
    again.clear();
    EXPECT_TRUE(again.save());
    EXPECT_TRUE(OpenFolders(file).find("/r3").empty());
    std::ofstream(file) << "ORD-FOLDERS-1 5:abc";
    EXPECT_TRUE(OpenFolders(file).find("/r3").empty());
    std::filesystem::remove_all(file.parent_path());
}
