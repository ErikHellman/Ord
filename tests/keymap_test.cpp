// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "keymap.h"
#include "settings.h"

#include <gtest/gtest.h>

#include <QSettings>
#include <QTemporaryDir>

#include <algorithm>

namespace ord {
namespace {

using namespace Qt::StringLiterals;

constexpr int ctrl = Qt::ControlModifier;
constexpr int alt = Qt::AltModifier;

const Command& command(CommandId id) {
    return *std::ranges::find(commands(), id, &Command::id);
}

int row_of(const ShortcutList& list, const QString& title) {
    for (int row = 0; row < list.count(); ++row) {
        if (list.data(list.index(row), ShortcutList::TitleRole) == title) {
            return row;
        }
    }
    return -1;
}

TEST(Keymap, GivesAKeyToOneCommand) {
    Keymap keymap;
    const Command& save = command(CommandId::Save);
    const Command& tab = command(CommandId::NewTab);
    keymap.set(save, {ctrl | Qt::Key_T});
    EXPECT_EQ(keymap.command(Qt::ControlModifier | Qt::Key_T), &save);
    EXPECT_EQ(keymap.command(Qt::ControlModifier | Qt::Key_S), nullptr);
    EXPECT_EQ(keymap.keys(tab), QList<int>{ctrl | Qt::Key_N}); // it had both
    keymap.set(tab, {ctrl | Qt::Key_T});
    EXPECT_TRUE(keymap.keys(save).empty());
    EXPECT_EQ(keymap.command(Qt::ControlModifier | Qt::Key_T), &tab);
    keymap.restore(save);
    EXPECT_EQ(keymap.command(Qt::ControlModifier | Qt::Key_S), &save);
    keymap.set(save, {ctrl | Qt::Key_S}); // the usual one is no change
    EXPECT_FALSE(keymap.isChanged(save));
    keymap.restoreAll();
    EXPECT_EQ(keymap.keys(tab).size(), 2);
}

TEST(Keymap, RefusesKeysThatDoSomethingElse) {
    EXPECT_EQ(problem_of(Qt::Key_A), KeyProblem::TypesText);
    EXPECT_EQ(problem_of(int{Qt::ShiftModifier} | Qt::Key_A), KeyProblem::TypesText);
    EXPECT_EQ(problem_of(Qt::Key_Return), KeyProblem::TypesText);
    EXPECT_EQ(problem_of(Qt::Key_F6), KeyProblem::None);
    EXPECT_EQ(problem_of(alt | Qt::Key_F4), KeyProblem::OfTheDesktop);
    EXPECT_EQ(problem_of(int{Qt::MetaModifier} | Qt::Key_A), KeyProblem::OfTheDesktop);
    EXPECT_EQ(problem_of(ctrl | alt | Qt::Key_F2), KeyProblem::OfTheDesktop);
    EXPECT_EQ(problem_of(alt | Qt::Key_3), KeyProblem::Fixed);
    EXPECT_EQ(problem_of(Qt::Key_Tab), KeyProblem::Fixed);
    EXPECT_EQ(problem_of(Qt::Key_Left), KeyProblem::Fixed);
    EXPECT_EQ(problem_of(ctrl | Qt::Key_Left), KeyProblem::None);
    EXPECT_TRUE(moves_in_text(ctrl | Qt::Key_Left));
}

TEST(Keymap, IsReadableInTheFile) {
    const QList<int> keys{ctrl | Qt::Key_Semicolon, Qt::Key_F2, ctrl | alt | Qt::Key_Up};
    EXPECT_EQ(Keymap::fromText(Keymap::toText(keys)), keys);
    EXPECT_EQ(Keymap::toText({ctrl | Qt::Key_S}), u"Ctrl+S"_s);
    EXPECT_TRUE(Keymap::fromText(u"nonsense; A; ; Ctrl+K, Ctrl+B"_s).empty());
}

TEST(ShortcutList, ChangesAndKeepsTheKeys) {
    const QTemporaryDir folder;
    const QString file = folder.filePath(u"ord.conf"_s);
    {
        Settings settings(file);
        ShortcutList& list = *settings.shortcuts();
        const int save = row_of(list, u"Save"_s);
        EXPECT_FALSE(list.check(save, Qt::Key_A, 0).value(u"problem"_s).toString().isEmpty());
        EXPECT_TRUE(
            list.check(save, Qt::Key_F, ctrl).value(u"question"_s).toString().contains(u"Find"));
        EXPECT_TRUE(list.check(save, Qt::Key_S, ctrl).value(u"question"_s).toString().isEmpty());
        list.set(save, Qt::Key_F2, 0);
        list.clear(row_of(list, u"Quit"_s));
        EXPECT_EQ(list.changes(), 2);
        EXPECT_EQ(list.data(list.index(save), ShortcutList::KeysRole), QStringList{u"F2"_s});
        EXPECT_TRUE(list.data(list.index(save), ShortcutList::ChangedRole).toBool());
    }
    Settings settings(file);
    EXPECT_EQ(settings.keymap().command(Qt::NoModifier | Qt::Key_F2)->id, CommandId::Save);
    EXPECT_TRUE(settings.keymap().keys(command(CommandId::Quit)).empty());
    settings.shortcuts()->restoreAll();
    EXPECT_FALSE(QSettings(file, QSettings::IniFormat).childGroups().contains(u"keys"_s));
}

TEST(ShortcutList, FindsNamesAndKeys) {
    const QTemporaryDir folder;
    Settings settings(folder.filePath(u"ord.conf"_s));
    ShortcutList& list = *settings.shortcuts();
    const int all = list.count();
    list.setFilter(u"ctrl+comma"_s);
    list.setFilter(u"ctrl+k"_s);
    EXPECT_GE(row_of(list, u"Find Everything"_s), 0);
    EXPECT_LT(list.count(), 6);
    list.setFilter(u"sidebar"_s);
    EXPECT_EQ(list.count(), 2);
    list.setFilter({});
    EXPECT_EQ(list.count(), all);
}

} // namespace
} // namespace ord
