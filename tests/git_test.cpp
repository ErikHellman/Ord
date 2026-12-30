// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/git.h"

#include <gtest/gtest.h>

#include <fstream>

using namespace ord;
using namespace std::string_literals;

TEST(GitStatus, ReadsBranchAndFiles) {
    const std::string hash(40, 'a');
    const std::string ids = " N... 100644 100644 100644 " + hash + ' ' + hash + ' ';
    const std::string output = "# branch.oid " + hash + "\0# branch.head main\0"s + "1 .M" + ids +
                               "a b.txt\0"s + "1 A." + ids + "new\0"s + "1 .D" + ids + "gone\0"s +
                               "2 R." + ids + "R100 to\0from\0"s +
                               "u UU N... 100644 100644 100644 100644 " + hash + ' ' + hash + ' ' +
                               hash + " both\0"s + "? dir/\0? x\0"s;
    const GitState state = parse_git_status(output);
    EXPECT_EQ(state.branch, "main");
    EXPECT_EQ(state.commit, hash);
    EXPECT_TRUE(state.dirty);
    EXPECT_EQ(state.marks, (std::map<std::string, GitMark>{{"a b.txt", GitMark::Changed},
                                                           {"new", GitMark::Added},
                                                           {"gone", GitMark::Changed},
                                                           {"to", GitMark::Added},
                                                           {"both", GitMark::Conflict},
                                                           {"dir/", GitMark::Untracked},
                                                           {"x", GitMark::Untracked}}));
}

TEST(GitStatus, KnowsARepositoryWithoutABranchOrACommit) {
    const GitState detached = parse_git_status("# branch.oid abc\0# branch.head (detached)\0"s);
    EXPECT_TRUE(detached.branch.empty());
    EXPECT_EQ(detached.commit, "abc");
    EXPECT_FALSE(detached.dirty);
    const GitState fresh = parse_git_status("# branch.oid (initial)\0# branch.head main\0"s);
    EXPECT_TRUE(fresh.commit.empty());
}

TEST(GitBlame, ReadsTheCommitOfEachLine) {
    const std::string one(40, '1');
    const std::string none(40, '0');
    const GitBlame blame = parse_git_blame(
        one +
        " 1 1 1\nauthor Ada\nauthor-mail <ada@example.com>\nauthor-time 1700000000\n"
        "summary First\nfilename a\n\tauthor of text\n" +
        none + " 2 2 1\nauthor Not Committed Yet\nfilename a\n\tb\n" + one + " 2 3\n\tc\n");
    EXPECT_EQ(blame.lines, (std::vector<std::uint32_t>{0, 1, 0}));
    ASSERT_EQ(blame.commits.size(), 2U);
    EXPECT_EQ(blame.commits[0].author, "Ada");
    EXPECT_EQ(blame.commits[0].mail, "ada@example.com");
    EXPECT_EQ(blame.commits[0].time, 1700000000);
    EXPECT_EQ(blame.commits[0].summary, "First");
    EXPECT_TRUE(blame.commits[0].committed());
    EXPECT_FALSE(blame.commits[1].committed());
}

TEST(GitFilters, OnlyThoseOfTheUserRun) {
    const std::string config = "global\0filter.lfs.clean\ngit-lfs clean\0"s
                               "local\0filter.lfs.clean\nevil\0"s
                               "local\0filter.x.process\nevil\0"s
                               "local\0filter.x.required\ntrue\0"s
                               "global\0filter.mine.clean\nok\0"s;
    EXPECT_EQ(filter_overrides(config), (std::vector<std::pair<std::string, std::string>>{
                                            {"filter.lfs.clean", "git-lfs clean"},
                                            {"filter.x.process", ""},
                                            {"filter.x.required", "false"}}));
}

TEST(GitRepository, IsAboveTheFile) {
    namespace fs = std::filesystem;
    const fs::path root = fs::path(testing::TempDir()) / "ord_git_place";
    fs::remove_all(root);
    fs::create_directories(root / "repo/.git");
    fs::create_directories(root / "repo/a/b");
    fs::create_directories(root / "tree/c");
    std::ofstream(root / "tree/.git") << "gitdir: ../repo/.git/worktrees/tree\n";
    EXPECT_EQ(find_repository(root / "repo/a/b/file"),
              (GitPlace{.root = root / "repo", .git = root / "repo/.git"}));
    EXPECT_EQ(find_repository(root / "tree/c"),
              (GitPlace{.root = root / "tree", .git = root / "repo/.git/worktrees/tree"}));
    fs::remove_all(root);
}
