// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "file_icon.h"
#include "folder_model.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDeadlineTimer>

#include <fstream>

namespace ord {
namespace {

namespace fs = std::filesystem;

class Tree : public testing::Test {
protected:
    void SetUp() override {
        root = fs::path(testing::TempDir()) /
               (std::string("ord_tree_") +
                testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::remove_all(root);
        for (const char* file : {"a/one.txt", "a/deep/two.txt", "b/three.txt", "four.md"}) {
            make(file);
        }
        model = std::make_unique<FolderModel>(root);
        ASSERT_TRUE(wait([&] { return model->count() == 3; }));
    }
    void TearDown() override {
        model.reset();
        fs::remove_all(root);
    }
    void make(const std::string& path) const {
        fs::create_directories((root / path).parent_path());
        std::ofstream(root / path) << path;
    }
    template <typename Condition>
    static bool wait(Condition condition) {
        const QDeadlineTimer limit(5000);
        while (!condition() && !limit.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 20);
        }
        return condition();
    }
    std::string rows() const {
        std::string all;
        for (int row = 0; row < model->count(); ++row) {
            const QModelIndex index = model->index(row, 0);
            all += std::string(
                       static_cast<std::size_t>(model->data(index, FolderModel::LevelRole).toInt()),
                       '-') +
                   model->data(index, FolderModel::NameRole).toString().toStdString() + ' ';
        }
        return all;
    }
    int role(int row, int role) const { return model->data(model->index(row, 0), role).toInt(); }

    fs::path root;
    std::unique_ptr<FolderModel> model;
};

} // namespace

TEST_F(Tree, OpensAndClosesFolders) {
    EXPECT_EQ(rows(), "a b four.md ");
    model->setOpen(0, true);
    ASSERT_TRUE(wait([&] { return model->count() == 5; }));
    EXPECT_EQ(rows(), "a -deep -one.txt b four.md ");
    EXPECT_EQ(model->parentOf(2), 0);
    EXPECT_EQ(model->parentOf(3), -1);
    EXPECT_EQ(model->fileAt(2), root / "a/one.txt");
    EXPECT_EQ(model->rowOf(root / "a/one.txt"), 2);
    model->setOpen(0, false);
    EXPECT_EQ(rows(), "a b four.md ");
    model->setOpen(2, true); // a file
    EXPECT_FALSE(model->isOpen(2));
}

TEST_F(Tree, FollowsTheDisk) {
    model->setOpen(0, true);
    ASSERT_TRUE(wait([&] { return model->count() == 5; }));
    make("a/new.txt");
    EXPECT_TRUE(wait([&] { return rows() == "a -deep -new.txt -one.txt b four.md "; })) << rows();
    fs::remove_all(root / "a");
    EXPECT_TRUE(wait([&] { return rows() == "b four.md "; })) << rows();
    fs::rename(root / "four.md", root / "0.md");
    EXPECT_TRUE(wait([&] { return rows() == "b 0.md "; })) << rows();
}

TEST_F(Tree, OpensTheFoldersOfTheLastTime) {
    model->setOpenFolders({"a", "a/deep", "gone"});
    EXPECT_TRUE(wait([&] { return rows() == "a -deep --two.txt -one.txt b four.md "; })) << rows();
    EXPECT_EQ(model->openFolders(), (std::vector<std::string>{"a", "a/deep", "gone"}));
}

TEST_F(Tree, RevealsAFileInAClosedFolder) {
    int found = -1;
    QObject::connect(model.get(), &FolderModel::revealed, [&](int row) { found = row; });
    model->reveal(root / "a/deep/two.txt");
    EXPECT_TRUE(wait([&] { return found == 2; }));
    EXPECT_EQ(rows(), "a -deep --two.txt -one.txt b four.md ");
}

TEST_F(Tree, FindsNamesInClosedFolders) {
    make("b/Åtta.txt");
    int found = -1;
    QObject::connect(model.get(), &FolderModel::revealed, [&](int row) { found = row; });
    model->search(QStringLiteral("T"), 1); // from "b"
    ASSERT_TRUE(wait([&] { return found >= 0; }));
    EXPECT_EQ(model->matches(), 4); // one.txt has a t, too
    EXPECT_EQ(model->currentMatch(), 3);
    EXPECT_EQ(model->fileAt(found), root / "b/three.txt");
    model->nextMatch(true);
    EXPECT_EQ(model->currentMatch(), 4);
    model->nextMatch(true);
    EXPECT_EQ(model->currentMatch(), 1);
    model->nextMatch(false);
    EXPECT_EQ(model->currentMatch(), 4);
    model->search(QStringLiteral("atta"), -1);
    EXPECT_EQ(model->matches(), 1);
    model->search(QStringLiteral("nothing"), -1);
    EXPECT_EQ(model->matches(), 0);
    EXPECT_EQ(model->currentMatch(), 0);
}

TEST_F(Tree, ShowsTabsAndMarks) {
    model->setTabs({{"four.md", {.tab = FolderModel::OpenTab, .modified = true, .shown = true}}});
    EXPECT_EQ(role(2, FolderModel::TabRole), FolderModel::OpenTab);
    EXPECT_EQ(role(2, FolderModel::ModifiedRole), 1);
    EXPECT_EQ(role(1, FolderModel::TabRole), FolderModel::NoTab);

    model->setMarks({{"a/one.txt", FolderModel::Changed},
                     {"a/deep/", FolderModel::Untracked},
                     {"b/three.txt", FolderModel::Added}});
    model->setOpenFolders({"a", "a/deep"});
    ASSERT_TRUE(wait([&] { return model->count() == 6; }));
    EXPECT_EQ(role(0, FolderModel::MarkRole), FolderModel::Changed);
    EXPECT_EQ(role(1, FolderModel::MarkRole), FolderModel::Untracked);
    EXPECT_EQ(role(2, FolderModel::MarkRole), FolderModel::Untracked); // in a new folder
    EXPECT_EQ(role(3, FolderModel::MarkRole), FolderModel::Changed);
    EXPECT_EQ(role(4, FolderModel::MarkRole), FolderModel::Added);
    EXPECT_EQ(role(5, FolderModel::MarkRole), FolderModel::NoMark);
}

TEST_F(Tree, RefusesNamesThatCannotBe) {
    EXPECT_TRUE(model->nameProblem(-1, QStringLiteral("new.txt")).isEmpty());
    EXPECT_FALSE(model->nameProblem(-1, QStringLiteral("four.md")).isEmpty());
    EXPECT_TRUE(model->nameProblem(-1, QStringLiteral("four.md"), 2).isEmpty()); // its own name
    EXPECT_FALSE(model->nameProblem(-1, QStringLiteral("a/b")).isEmpty());
    EXPECT_FALSE(model->nameProblem(-1, QStringLiteral(" ")).isEmpty());
    EXPECT_FALSE(model->nameProblem(-1, QStringLiteral("..")).isEmpty());
}

TEST_F(Tree, SaysWhyAFolderHasNoRows) {
    FolderModel none(root / "none");
    EXPECT_TRUE(wait([&] { return !none.problem().isEmpty(); }));
}

TEST(FileIcon, HasTheShapeAndColorOfTheLanguage) {
    EXPECT_EQ(icon_of("a.cpp").shape, "code");
    EXPECT_EQ(icon_of("a.cpp").color, SyntaxKind::Keyword);
    EXPECT_EQ(icon_of("a.txt").shape, "document");
    EXPECT_FALSE(icon_of("a.txt").color.has_value());
    EXPECT_EQ(icon_of("build.zig").color, SyntaxKind::Keyword);
    EXPECT_EQ(icon_of("a.csv").shape, "table");
}

} // namespace ord
