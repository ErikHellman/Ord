// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "archive_viewer.h"

#include <gtest/gtest.h>

using namespace ord;
using namespace Qt::StringLiterals;

namespace {

// a/ b/ c.txt, d.txt and e.txt
ArchiveTree sample() {
    ArchiveTree tree;
    const auto add = [&tree](const char* name, int parent, bool folder) {
        const auto number = static_cast<std::int32_t>(tree.nodes.size());
        tree.nodes.push_back(
            {.name = name, .parent = parent, .folder = folder, .size = 1, .children = {}});
        (parent < 0 ? tree.top : tree.nodes[static_cast<std::size_t>(parent)].children)
            .push_back(number);
    };
    add("a", -1, true);
    add("b", 0, true);
    add("c.txt", 1, false);
    add("d.txt", 0, false);
    add("e.txt", -1, false);
    return tree;
}

QString show(const ArchiveModel& model) {
    QString all;
    for (int row = 0; row < model.count(); ++row) {
        all += QString(model.data(model.index(row), ArchiveModel::LevelRole).toInt(), u' ') +
               model.data(model.index(row), ArchiveModel::NameRole).toString() + u'\n';
    }
    return all;
}

} // namespace

TEST(ArchiveModels, FoldersOpenAndClose) {
    ArchiveModel model;
    model.setTree(sample());
    EXPECT_EQ(show(model), "a\ne.txt\n"_L1);
    model.setOpen(0, true);
    EXPECT_EQ(show(model), "a\n b\n d.txt\ne.txt\n"_L1);
    model.setOpen(1, true);
    EXPECT_EQ(show(model), "a\n b\n  c.txt\n d.txt\ne.txt\n"_L1);
    EXPECT_EQ(model.pathOf(2), "a/b/c.txt"_L1);
    EXPECT_EQ(model.parentOf(2), 1);
    EXPECT_EQ(model.parentOf(3), 0);
    EXPECT_EQ(model.parentOf(4), -1);
    // Folders in a folder keep their state.
    model.setOpen(0, false);
    model.setOpen(0, true);
    EXPECT_EQ(model.count(), 5);
    model.setOpen(0, false, true);
    model.setOpen(0, true);
    EXPECT_EQ(model.count(), 4);
    model.setOpen(0, true, true);
    EXPECT_EQ(model.count(), 5);
    model.setOpen(4, true); // a file
    model.setOpen(-1, true);
    model.setOpen(99, true);
    EXPECT_EQ(model.count(), 5);
}

TEST(ArchiveModels, OpenFoldersStayOpenWhenTheFileChanges) {
    ArchiveModel model;
    model.setTree(sample());
    model.setOpen(0, true);
    ArchiveTree next = sample();
    next.nodes[3].name = "new.txt";
    model.setTree(std::move(next));
    EXPECT_EQ(show(model), "a\n b\n new.txt\ne.txt\n"_L1);
}

TEST(ArchiveModels, ASingleFolderAtTheTopIsOpen) {
    ArchiveTree tree = sample();
    tree.top.pop_back();
    ArchiveModel model;
    model.setTree(std::move(tree));
    EXPECT_EQ(show(model), "a\n b\n d.txt\n"_L1);
}
