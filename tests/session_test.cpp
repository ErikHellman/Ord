// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/session.h"

#include <gtest/gtest.h>

#include <fstream>

using namespace ord;

TEST(Session, ComesBackAsItWas) {
    const Session session{
        .windows = {{.folder = "/home/a", .tabs = {}},
                    {.folder = {},
                     .tabs = {{.file = "/a b"},
                              {.file = "/c\n1:", .copy = "x-1", .language = "json"},
                              {.copy = "x-2"},
                              {.file = "/d", .read_only = true}},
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
    const Session session{
        .windows = {{.folder = "/x", .tabs = {{.file = "/a"}, {.file = "/b"}}, .current = 1}}};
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
    wrong.windows[0].tabs[0].file = "relative";
    EXPECT_FALSE(Session::decode(wrong.encode()));
}

TEST(Session, ForgetsATab) {
    Session::Window window{
        .tabs = {{.file = "/a"}, {.file = "/b"}, {.file = "/c"}}, .current = 1, .beside = 2};
    window.remove(0);
    EXPECT_EQ(window.current, 0U);
    EXPECT_EQ(window.beside, 1U);
    window.remove(0);
    EXPECT_EQ(window.tabs[window.current].file, "/c");
    EXPECT_FALSE(window.beside.has_value());
    window.remove(0);
    EXPECT_EQ(window.current, 0U);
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
