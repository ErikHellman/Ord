// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/file.h"

#include <gtest/gtest.h>

#include <csignal>
#include <fstream>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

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

TEST_F(LoadFile, ReadsTextAndFormat) {
    std::ofstream(path, std::ios::binary) << "a\r\nb\r\n";
    const auto file = ord::load_file(path);
    ASSERT_TRUE(file);
    EXPECT_EQ(file->text.str(), "a\nb\n");
    EXPECT_EQ(file->format.line_ending, ord::LineEnding::CrLf);
    EXPECT_EQ(file->stamp, ord::stamp_of(path));
    EXPECT_EQ(file->stamp.size, 6U);
}

TEST_F(LoadFile, ReadsEmptyFile) {
    std::ofstream{path};
    const auto file = ord::load_file(path);
    ASSERT_TRUE(file);
    EXPECT_TRUE(file->text.empty());
}

TEST_F(LoadFile, ReadsFileWithoutSize) {
    const auto file = ord::load_file("/proc/self/status");
    ASSERT_TRUE(file);
    EXPECT_GT(file->text.line_count(), 10U);
}

TEST_F(LoadFile, ReportsErrors) {
    EXPECT_EQ(ord::load_file(path).error(), std::errc::no_such_file_or_directory);
    EXPECT_EQ(ord::load_file(testing::TempDir()).error(), std::errc::is_a_directory);
}

namespace {

namespace fs = std::filesystem;
using ord::SaveError;
using ord::Text;

class SaveFile : public testing::Test {
protected:
    void SetUp() override {
        const auto* info = testing::UnitTest::GetInstance()->current_test_info();
        folder = fs::path(testing::TempDir()) / (std::string("ord_save_") + info->name());
        fs::remove_all(folder);
        fs::create_directory(folder);
        path = folder / "file.txt";
    }
    void TearDown() override {
        fs::permissions(folder, fs::perms::owner_all);
        fs::remove_all(folder);
    }
    void put(std::string_view content) const { std::ofstream(path, std::ios::binary) << content; }
    std::string content() const {
        std::ifstream in(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), {}};
    }
    std::size_t files() const {
        return static_cast<std::size_t>(
            std::distance(fs::directory_iterator(folder), fs::directory_iterator()));
    }

    fs::path folder;
    fs::path path;
};

} // namespace

TEST_F(SaveFile, MakesANewFileWithTheUsualPermissions) {
    const auto stamp = ord::save_file(path, Text("new\n"), {}, ord::FileStamp{});
    ASSERT_TRUE(stamp);
    EXPECT_EQ(*stamp, ord::stamp_of(path));
    EXPECT_EQ(content(), "new\n");
    const mode_t mask = ::umask(0);
    ::umask(mask);
    EXPECT_EQ(static_cast<mode_t>(fs::status(path).permissions()), 0666U & ~mask);
    EXPECT_EQ(files(), 1U);
}

TEST_F(SaveFile, KeepsPermissionsAndAttributes) {
    put("old");
    fs::permissions(path, fs::perms(0751));
    const bool attributes = ::setxattr(path.c_str(), "user.ord", "x", 1, 0) == 0;
    ASSERT_TRUE(ord::save_file(path, Text("new"), {}, ord::stamp_of(path)));
    EXPECT_EQ(content(), "new");
    EXPECT_EQ(fs::status(path).permissions(), fs::perms(0751));
    if (attributes) {
        char value = 0;
        EXPECT_EQ(::getxattr(path.c_str(), "user.ord", &value, 1), 1);
        EXPECT_EQ(value, 'x');
    }
    EXPECT_EQ(files(), 1U);
}

TEST_F(SaveFile, KeepsSymbolicLinks) {
    put("old");
    fs::create_symlink("file.txt", folder / "link");
    fs::create_symlink(folder / "link", folder / "second");
    ASSERT_TRUE(ord::save_file(folder / "second", Text("new"), {}));
    EXPECT_TRUE(fs::is_symlink(folder / "link"));
    EXPECT_TRUE(fs::is_symlink(folder / "second"));
    EXPECT_EQ(content(), "new");

    fs::create_symlink("later.txt", folder / "dangling");
    ASSERT_TRUE(ord::save_file(folder / "dangling", Text("x"), {}));
    EXPECT_TRUE(fs::is_symlink(folder / "dangling"));
    EXPECT_TRUE(fs::is_regular_file(folder / "later.txt"));
}

TEST_F(SaveFile, KeepsHardLinks) {
    put("old and longer");
    fs::create_hard_link(path, folder / "same");
    ASSERT_TRUE(ord::save_file(path, Text("new"), {}));
    EXPECT_EQ(content(), "new");
    EXPECT_TRUE(fs::equivalent(path, folder / "same"));
}

TEST_F(SaveFile, WritesInAFolderThatIsReadOnly) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "root can write everywhere";
    }
    put("old and longer");
    fs::permissions(folder, fs::perms(0555));
    ASSERT_TRUE(ord::save_file(path, Text("new"), {}));
    EXPECT_EQ(content(), "new");
    EXPECT_EQ(ord::save_file(folder / "other", Text("x"), {}).error().code,
              std::errc::permission_denied);
}

TEST_F(SaveFile, DoesNotReplaceAReadOnlyFile) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "root can write everywhere";
    }
    put("old");
    fs::permissions(path, fs::perms(0444));
    const auto result = ord::save_file(path, Text("new"), {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, std::errc::permission_denied);
    EXPECT_EQ(content(), "old");
}

TEST_F(SaveFile, SeesAChangeByAnotherProgram) {
    put("old");
    const ord::FileStamp stamp = ord::stamp_of(path);
    put("changed outside");
    auto result = ord::save_file(path, Text("mine"), {}, stamp);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().kind, SaveError::Kind::ChangedOnDisk);
    result = ord::save_file(path, Text("mine"), {}, ord::FileStamp{});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().kind, SaveError::Kind::ChangedOnDisk);
    EXPECT_EQ(content(), "changed outside");
    EXPECT_TRUE(ord::save_file(path, Text("mine"), {}));
    EXPECT_EQ(content(), "mine");
}

TEST_F(SaveFile, LeavesTheFileWhenACharacterHasNoCode) {
    const ord::TextFormat latin{.encoding = ord::Encoding::Windows1252};
    for (const bool linked : {false, true}) {
        put("old");
        if (linked) {
            fs::create_hard_link(path, folder / "same");
        }
        const auto result = ord::save_file(path, Text("ab🍯"), latin);
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().kind, SaveError::Kind::Unencodable);
        EXPECT_EQ(result.error().offset, 2U);
        EXPECT_EQ(content(), "old");
    }
    EXPECT_EQ(files(), 2U);
}

TEST_F(SaveFile, LeavesTheFileWhenTheDiskIsFull) {
    // /dev/full is no regular file, so use the size limit of this process instead.
    put("old");
    const auto save_with_limit = [&] {
        ::signal(SIGXFSZ, SIG_IGN);
        const rlimit limit{.rlim_cur = 1000, .rlim_max = 1000};
        ::setrlimit(RLIMIT_FSIZE, &limit);
        const auto result = ord::save_file(path, Text(std::string(100'000, 'x')), {});
        ::_exit(!result && result.error().code == std::errc::file_too_large ? 0 : 1);
    };
    EXPECT_EXIT(save_with_limit(), testing::ExitedWithCode(0), "");
    EXPECT_EQ(content(), "old");
    EXPECT_EQ(files(), 1U);
}

TEST_F(SaveFile, ReportsAMissingFolder) {
    const auto result = ord::save_file(folder / "no" / "file", Text("x"), {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, std::errc::no_such_file_or_directory);
}
