// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "fuzzy.h"
#include "keymap.h"
#include "picker.h"

#include <gtest/gtest.h>

#include <set>

namespace ord {
namespace {

using namespace Qt::StringLiterals;

int score(const QString& query, const QString& text) {
    const auto match = fuzzy_match(query, text);
    return match ? match->score : -1;
}

QStringList names(const Picker& picker) {
    QStringList all;
    for (int i = 0; i < picker.count(); ++i) {
        all.append(picker.data(picker.index(i), Qt::DisplayRole).toString());
    }
    return all;
}

TEST(Fuzzy, FindsLettersInTheirOrder) {
    EXPECT_GT(score(u"nt"_s, u"New Tab"_s), 0);
    EXPECT_EQ(score(u"tn"_s, u"New Tab"_s), -1);
    EXPECT_EQ(score(u"newtabs"_s, u"New Tab"_s), -1);
    EXPECT_GT(score(u"tab new"_s, u"New Tab"_s), 0); // words in any order
    EXPECT_GE(score(u""_s, u"New Tab"_s), 0);
    EXPECT_GT(score(u"å"_s, u"Åre"_s), 0);
    EXPECT_EQ(score(u"a"_s, u""_s), -1);
}

TEST(Fuzzy, PrefersStartsOfWordsAndRunsOfLetters) {
    EXPECT_GT(score(u"nt"_s, u"New Tab"_s), score(u"nt"_s, u"Find Next"_s));
    EXPECT_GT(score(u"main"_s, u"main.cpp"_s), score(u"main"_s, u"my_a_i_n.cpp"_s));
    EXPECT_GT(score(u"save"_s, u"Save"_s), score(u"save"_s, u"Save As…"_s));
    EXPECT_EQ(fuzzy_match(u"tab", u"a Tab")->places, (QList<qsizetype>{2, 3, 4}));
}

TEST(Fuzzy, MarksTheLetters) {
    EXPECT_EQ(marked_html(u"a<b>c", {0, 1, 4}), u"<b>a&lt;</b>b&gt;<b>c</b>"_s);
    EXPECT_EQ(marked_html(u"ab", {}), u"ab"_s);
}

TEST(PickerRows, ArticlesComeLastOrAlone) {
    std::vector<Picker::Entry> entries;
    entries.push_back({.title = u"Split Editor"_s});
    Picker picker(Picker::Mode::Everything, {}, std::move(entries));
    QStringList asked;
    picker.articles = [&](const QString& query, bool only) {
        asked.append(query + (only ? u" only"_s : QString()));
        std::vector<Picker::Entry> found;
        found.push_back({.title = u"Side by side"_s, .article = true});
        return found;
    };
    picker.setText(u"split"_s);
    EXPECT_EQ(names(picker), (QStringList{u"Split Editor"_s, u"Side by side"_s}));
    picker.setText(u"? split"_s);
    EXPECT_EQ(names(picker), QStringList{u"Side by side"_s});
    EXPECT_EQ(asked, (QStringList{u"split"_s, u"split only"_s}));
    picker.setText(u">split"_s);
    EXPECT_EQ(names(picker), QStringList{u"Split Editor"_s});
    picker.setText({});
    EXPECT_EQ(names(picker), QStringList{u"Split Editor"_s});
}

TEST(PickerRows, AreOrderedByTheirMatch) {
    int ran = 0;
    std::vector<Picker::Entry> entries;
    entries.push_back({.title = u"Open"_s, .run = [&] { ran = 1; }});
    entries.push_back({.title = u"Rust"_s, .names = {u"rs"_s}, .run = [&] { ran = 2; }});
    entries.push_back({.title = u"rows.txt"_s, .document = true});
    Picker picker(Picker::Mode::Everything, {}, std::move(entries));
    EXPECT_EQ(picker.count(), 3);
    EXPECT_EQ(picker.current(), 0);
    picker.setText(u"rs"_s);
    EXPECT_EQ(names(picker), (QStringList{u"Rust"_s, u"rows.txt"_s}));
    bool closed = false;
    QObject::connect(&picker, &Picker::closed, [&] { closed = true; });
    picker.choose(0);
    EXPECT_TRUE(closed);
    EXPECT_EQ(ran, 2);
    picker.setText(u"zzz"_s);
    EXPECT_EQ(picker.current(), -1);
    picker.choose(-1);
    EXPECT_EQ(ran, 2);
}

TEST(PickerRows, FindWordsInTheDetailAndTheKeys) {
    std::vector<Picker::Entry> entries;
    entries.push_back({.title = u"main.cpp"_s, .detail = u"~/code/ord"_s});
    entries.push_back({.title = u"Save"_s, .keys = {u"Ctrl"_s, u"S"_s}});
    Picker picker(Picker::Mode::Everything, {}, std::move(entries));
    picker.setText(u"main ord"_s);
    EXPECT_EQ(picker.count(), 1);
    EXPECT_EQ(picker.data(picker.index(0), Picker::DetailRole).toString(), u"~/code/<b>ord</b>"_s);
    picker.setText(u"ctrl+s"_s);
    EXPECT_EQ(names(picker), (QStringList{u"Save"_s}));
}

TEST(PickerRows, TakeAPreviewBack) {
    int shown = 0;
    std::vector<Picker::Entry> entries;
    entries.push_back({.title = u"a"_s, .run = [&] { shown = 10; }, .preview = [&] { shown = 1; }});
    entries.push_back({.title = u"b"_s, .preview = [&] { shown = 2; }});
    Picker picker(Picker::Mode::Languages, {}, std::move(entries));
    picker.restore = [&] { shown = 0; };
    picker.setText(u"a"_s);
    EXPECT_EQ(shown, 0); // not before an arrow is pressed
    picker.setText({});
    picker.step(true);
    EXPECT_EQ(shown, 2);
    picker.step(true); // from the last one to the first one
    EXPECT_EQ(shown, 1);
    picker.cancel();
    EXPECT_EQ(shown, 0);
    picker.choose(0);
    EXPECT_EQ(shown, 10);
}

TEST(PickerRows, GoToALine) {
    QString line;
    Picker picker(Picker::Mode::Everything, {}, {{.title = u"a"_s}});
    picker.restore = [&] { line = u"back"_s; };
    picker.goToLine = [&](QStringView text) {
        line = text.toString();
        return Picker::LineAnswer{.message = u"shown"_s, .failed = text == u"x"};
    };
    picker.setText(u":4"_s);
    EXPECT_EQ(line, u"4"_s);
    EXPECT_EQ(picker.message(), u"shown"_s);
    EXPECT_EQ(picker.count(), 0);
    picker.setText({});
    EXPECT_EQ(line, u"back"_s);
    EXPECT_EQ(picker.count(), 1);
    picker.setText(u":7"_s);
    picker.choose(-1);
    EXPECT_EQ(line, u"7"_s);
    picker.setText(u":x"_s);
    EXPECT_TRUE(picker.failed());
    picker.choose(-1);
    EXPECT_EQ(line, u"back"_s);
}

TEST(CommandTable, HasEachKeyAndNameOnce) {
    std::set<int> keys;
    std::set<std::string> names;
    for (const Command& command : commands()) {
        EXPECT_TRUE(names.insert(command.name).second) << command.name;
        for (const int key : command.keys) {
            EXPECT_TRUE(keys.insert(key).second) << command.name;
            EXPECT_EQ(Keymap().command(QKeyCombination::fromCombined(key)), &command);
            EXPECT_EQ(problem_of(key), KeyProblem::None) << command.name;
        }
    }
    EXPECT_EQ(
        key_caps(QKeyCombination(Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_S).toCombined()),
        (QStringList{u"Ctrl"_s, u"Shift"_s, u"S"_s}));
}

TEST(PickerList, ShowsOnlyCommandsAfterAnAngle) {
    std::vector<Picker::Entry> entries;
    entries.push_back({.title = u"save.txt"_s, .document = true});
    entries.push_back({.title = u"Save"_s});
    entries.push_back({.title = u"Undo"_s});
    entries.push_back({.title = u"saver.cpp"_s, .document = true, .only_found = true});
    Picker picker(Picker::Mode::Everything, {}, std::move(entries));
    picker.setText(u">"_s);
    EXPECT_EQ(names(picker), (QStringList{u"Save"_s, u"Undo"_s}));
    picker.setText(u"> sav"_s);
    EXPECT_EQ(names(picker), QStringList{u"Save"_s});
    EXPECT_EQ(picker.data(picker.index(0), Picker::TitleRole).toString(), u"<b>Sav</b>e"_s);
}

} // namespace
} // namespace ord
