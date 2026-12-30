// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/folder.h"

#include <gtest/gtest.h>

#include <fstream>

using namespace ord;

namespace {

class Folder : public testing::Test {
protected:
    void SetUp() override {
        root = std::filesystem::path(testing::TempDir()) /
               testing::UnitTest::GetInstance()->current_test_info()->name();
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root);
    }
    void TearDown() override { std::filesystem::remove_all(root); }
    void make(const std::string& path) const {
        std::filesystem::create_directories((root / path).parent_path());
        std::ofstream(root / path) << path;
    }
    std::vector<std::string> names(const std::string& folder = {}) const {
        std::vector<std::string> all;
        for (const FolderEntry& entry : list_folder(root / folder).value()) {
            all.push_back(entry.name + (entry.folder ? "/" : ""));
        }
        return all;
    }

    std::filesystem::path root;
};

} // namespace

TEST(FolderNames, HaveTheOrderOfPeople) {
    EXPECT_TRUE(name_before("file2", "file10"));
    EXPECT_FALSE(name_before("file10", "file2"));
    EXPECT_TRUE(name_before("a.txt", "B.txt"));
    EXPECT_TRUE(name_before("a", "ab"));
    EXPECT_FALSE(name_before("a", "a"));
    EXPECT_NE(name_before("A", "a"), name_before("a", "A"));
    EXPECT_NE(name_before("x01", "x1"), name_before("x1", "x01"));
    EXPECT_TRUE(name_before("99999999999999999999998", "99999999999999999999999"));
}

TEST_F(Folder, ListsFoldersFirst) {
    make("b.txt");
    make("A.txt");
    make("sub/x");
    make(".hidden");
    make(".git/config");
    EXPECT_EQ(names(), (std::vector<std::string>{"sub/", ".hidden", "A.txt", "b.txt"}));
    EXPECT_EQ(list_folder(root / "none").error(), std::errc::no_such_file_or_directory);
}

TEST_F(Folder, ShowsLinksAndDoesNotFollowThemInTheIndex) {
    make("real/file");
    std::filesystem::create_directory_symlink(root, root / "real/up");
    std::filesystem::create_symlink("nothing", root / "broken");
    EXPECT_EQ(names("real"), (std::vector<std::string>{"up/", "file"}));
    EXPECT_EQ(names(), (std::vector<std::string>{"real/", "broken"}));
    const FolderIndex index = index_folder(root, 100);
    ASSERT_EQ(index.entries.size(), 4U);
    EXPECT_EQ(index.entries[1], (FolderIndex::Entry{.path = "real/up", .folder = true}));
}

TEST_F(Folder, IndexSkipsTheWorkOfToolsAndHasALimit) {
    make("node_modules/a/b.js");
    make("src/deep/one.cpp");
    make("src/two.cpp");
    make("three.md");
    std::vector<std::string> paths;
    for (const FolderIndex::Entry& entry : index_folder(root, 100).entries) {
        paths.push_back(entry.path);
    }
    EXPECT_EQ(paths, (std::vector<std::string>{"node_modules", "src", "src/deep",
                                               "src/deep/one.cpp", "src/two.cpp", "three.md"}));
    const FolderIndex part = index_folder(root, 2);
    EXPECT_TRUE(part.more);
    EXPECT_EQ(part.entries.back().path, "src/two.cpp");
    std::stop_source stop;
    stop.request_stop();
    EXPECT_TRUE(index_folder(root, 100, stop.get_token()).entries.empty());
}

TEST_F(Folder, NeverReplacesAFile) {
    make("one");
    EXPECT_EQ(create_file(root / "one"), std::errc::file_exists);
    EXPECT_FALSE(create_file(root / "two"));
    EXPECT_EQ(rename_file(root / "one", root / "two"), std::errc::file_exists);
    EXPECT_FALSE(rename_file(root / "one", root / "three"));
    EXPECT_EQ(names(), (std::vector<std::string>{"three", "two"}));
    EXPECT_EQ(rename_file(root / "none", root / "four"), std::errc::no_such_file_or_directory);
}
