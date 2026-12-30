// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "help.h"

#include <QFile>
#include <QRegularExpression>

#include <gtest/gtest.h>

using namespace ord;
using namespace Qt::StringLiterals;

namespace {

const HelpBook& book() {
    return HelpBook::instance();
}

std::string first(const QString& query, const Keymap& keymap = {}) {
    const auto hits = book().find(query, keymap);
    return hits.empty() ? "" : hits.front().article->id.toStdString();
}

bool good(const QString& query) {
    const auto hits = book().find(query, {});
    return !hits.empty() && hits.front().good;
}

} // namespace

TEST(Help, AllArticlesAreComplete) {
    ASSERT_GE(book().articles().size(), 25U);
    static const QRegularExpression mark(u"\\{[^}]*\\}"_s);
    static const QRegularExpression picture(u"\\]\\(([^)]*)\\)"_s);
    for (const HelpArticle& article : book().articles()) {
        SCOPED_TRACE(article.id.toStdString());
        EXPECT_FALSE(article.section.isEmpty());
        EXPECT_FALSE(article.title.isEmpty());
        // Each {name} is a command.
        EXPECT_FALSE(HelpBook::textOf(article, {}).contains(mark));
        for (const auto& match : picture.globalMatch(article.text)) {
            ASSERT_TRUE(match.captured(1).startsWith("cid:"_L1));
            EXPECT_TRUE(QFile::exists(u":/help/"_s + match.captured(1).mid(4)));
        }
        EXPECT_EQ(first(article.title), article.id.toStdString());
    }
}

TEST(Help, FindsWhatPeopleAskFor) {
    EXPECT_EQ(first(u"save as root"_s), "save-as-root");
    EXPECT_EQ(first(u"multiple cursors"_s), "several-carets");
    EXPECT_EQ(first(u"how do I compare two files side by side?"_s), "split");
    EXPECT_EQ(first(u"dark mode"_s), "themes");
    EXPECT_EQ(first(u"ssh"_s), "hosts");
    EXPECT_EQ(first(u"unsaved"_s), "nothing-is-lost");
    EXPECT_EQ(first(u"highlight pdf"_s), "annotate-pdf");
    EXPECT_TRUE(good(u"regex"_s));
}

TEST(Help, AcceptsTypingMistakes) {
    EXPECT_EQ(first(u"mutliple cusrors"_s), "several-carets");
    EXPECT_EQ(first(u"anotate"_s), "annotate-pdf");
    EXPECT_TRUE(is_nearly(u"moer", u"more"));
    EXPECT_FALSE(is_nearly(u"foo", u"for"));
    EXPECT_FALSE(is_nearly(u"table", u"cabin"));
}

TEST(Help, GivesTheNearestArticlesIfNoneIsGood) {
    for (const QString& query : {u"xyzzyq"_s, u"bake a cake with qwerty"_s}) {
        const auto hits = book().find(query, {});
        ASSERT_FALSE(hits.empty());
        EXPECT_LE(hits.size(), 5U);
        EXPECT_FALSE(hits.front().good);
    }
    EXPECT_EQ(book().find({}, {}).size(), book().articles().size());
}

TEST(Help, KnowsTheKeysOfTheUser) {
    EXPECT_EQ(first(u"ctrl+shift+m"_s), "several-carets");
    EXPECT_EQ(first(u"Cmd + Shift + M"_s), "several-carets");
    EXPECT_EQ(first(u"F1"_s), "keys");
    Keymap keymap;
    const auto command = std::ranges::find(commands(), CommandId::MultiLine, &Command::id);
    keymap.set(*command, {QKeyCombination(Qt::ControlModifier, Qt::Key_F7).toCombined()});
    EXPECT_EQ(first(u"ctrl+f7"_s, keymap), "several-carets");
    const HelpArticle& article = *book().find(u"several-carets"_s);
    EXPECT_TRUE(HelpBook::textOf(article, keymap).contains("`Ctrl+F7`"_L1));
    keymap.set(*command, {});
    EXPECT_TRUE(HelpBook::textOf(article, keymap).contains(u"“Multi-Line Editing”"_s));
}
