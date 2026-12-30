// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "editor_view.h"
#include "search.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QEventLoop>

namespace ord {
namespace {

using namespace Qt::StringLiterals;

class Find : public testing::Test {
protected:
    void load(std::string_view text) {
        view.start();
        document.create(Text(text));
        view.setSize(QSizeF(400, 300));
        view.setDocument(&document);
        search = std::make_unique<Search>(&document);
        search->setText({});
        search->setRegex(false);
        search->setMatchCase(false);
        view.setSearch(search.get());
    }
    void settle() const {
        const QDeadlineTimer limit(5000);
        do {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        } while (search->busy() && !limit.hasExpired());
        EXPECT_FALSE(search->busy());
    }
    void find(const QString& text) const {
        search->setText(text);
        settle();
    }
    std::string status() const { return search->status().toStdString(); }
    std::string selected() const {
        const Selection main = view.selections().front();
        return std::to_string(main.begin()) + "-" + std::to_string(main.end());
    }

    Document document;
    EditorView view;
    std::unique_ptr<Search> search;
};

TEST_F(Find, CountsAndSteps) {
    load("a b a b a");
    view.setCaret(3);
    search->openBar(false);
    find(u"a"_s);
    EXPECT_EQ(status(), "2 of 3"); // the first one after the caret
    search->next();
    EXPECT_EQ(status(), "3 of 3");
    search->openBar(true); // stays there
    EXPECT_EQ(status(), "3 of 3");
    search->next();
    EXPECT_EQ(status(), "1 of 3");
    search->previous();
    EXPECT_EQ(status(), "3 of 3");
    EXPECT_EQ(selected(), "3-3"); // only shown while the bar is open
    search->close();
    EXPECT_EQ(selected(), "8-9");
    EXPECT_TRUE(search->matches().empty());
    search->previous(); // goes on with a closed bar
    EXPECT_EQ(selected(), "4-5");
    view.setCaret(0);
    search->next();
    EXPECT_EQ(selected(), "0-1");
    view.setCaret(9);
    search->previous();
    EXPECT_EQ(selected(), "8-9");
}

TEST_F(Find, StaysAtTheMatchWhileTheTextGetsLonger) {
    load("ab abc abcd");
    search->openBar(false);
    find(u"ab"_s);
    search->next();
    EXPECT_EQ(status(), "2 of 3");
    find(u"abc"_s);
    EXPECT_EQ(status(), "1 of 2"); // the same place
    find(u"abcd"_s);
    EXPECT_EQ(status(), "1 of 1");
    find(u"abcde"_s);
    EXPECT_EQ(status(), "No matches");
    EXPECT_TRUE(search->failed());
    search->setRegex(true);
    find(u"(a"_s);
    EXPECT_EQ(status(), "Invalid pattern");
}

TEST_F(Find, StartsWithTheSelection) {
    load("one two\none");
    view.setSelections({{.anchor = 0, .caret = 3}}, 0);
    search->openBar(false);
    settle();
    EXPECT_EQ(search->text(), u"one"_s);
    EXPECT_EQ(status(), "1 of 2");
    search->close();
    view.setSelections({{.anchor = 4, .caret = 7}}, 0);
    search->useSelection();
    settle();
    EXPECT_FALSE(search->isOpen());
    EXPECT_EQ(search->text(), u"two"_s);
    EXPECT_EQ(selected(), "4-7");
    view.setSelections({{.anchor = 4, .caret = 9}}, 0);
    search->useSelection(); // two lines
    EXPECT_EQ(search->text(), u"two"_s);
}

TEST_F(Find, FollowsEdits) {
    load("a-a-a");
    search->openBar(false);
    find(u"a"_s);
    search->next();
    EXPECT_EQ(status(), "2 of 3");
    const Edit edit{.offset = 0, .removed = 1, .inserted = "bbb"};
    document.edit({&edit, 1}, {});
    EXPECT_EQ(search->matches(), (std::vector<Match>{{4, 5}, {6, 7}})); // moved at once
    settle();
    EXPECT_EQ(search->matches(), (std::vector<Match>{{4, 5}, {6, 7}}));
}

TEST_F(Find, ReplacesOneByOne) {
    load("cat cat cat");
    search->openBar(true);
    find(u"cat"_s);
    search->setReplacement(u"cats"_s);
    search->replace();
    settle();
    EXPECT_EQ(document.text().str(), "cats cat cat");
    EXPECT_EQ(status(), "2 of 3"); // the next one, not the new text
    search->replace();
    settle();
    EXPECT_EQ(document.text().str(), "cats cats cat");
    document.undo();
    EXPECT_EQ(document.text().str(), "cats cat cat");
    document.undo();
    EXPECT_EQ(document.text().str(), "cat cat cat");
}

TEST_F(Find, ReplacesAllInOneStep) {
    load("a1 b2 c3");
    search->openBar(true);
    search->setRegex(true);
    find(u"(\\w)(\\d)"_s);
    search->setReplacement(u"$3"_s);
    EXPECT_EQ(status(), "No such group");
    search->replaceAll();
    EXPECT_EQ(document.text().str(), "a1 b2 c3");
    search->setReplacement(u"$2$1"_s);
    search->replaceAll();
    EXPECT_EQ(status(), "Replacing…");
    settle();
    EXPECT_EQ(document.text().str(), "1a 2b 3c");
    EXPECT_EQ(status(), "3 replaced");
    document.undo();
    EXPECT_EQ(document.text().str(), "a1 b2 c3");
}

TEST_F(Find, ReplacesNothingIfTheTextChangesFirst) {
    load("aaa");
    search->openBar(true);
    find(u"a"_s);
    search->setReplacement(u"b"_s);
    search->replaceAll();
    const Edit edit{.offset = 0, .removed = 0, .inserted = "x"};
    document.edit({&edit, 1}, {});
    settle();
    EXPECT_EQ(document.text().str(), "xaaa");
    EXPECT_EQ(search->matches().size(), 3U);
}

TEST_F(Find, KeepsTheFirstLineBelowTheBar) {
    std::string lines;
    for (int i = 0; i < 100; ++i) {
        lines += "line " + std::to_string(i) + "\n";
    }
    load(lines);
    const double before = view.scrollY();
    view.setTopInset(48);
    EXPECT_EQ(view.scrollY(), before - 48);
    view.setTopInset(0);
    EXPECT_EQ(view.scrollY(), before);
    // In the middle of the text, nothing moves.
    view.scrollTo(0, 500);
    view.setTopInset(48);
    EXPECT_EQ(view.scrollY(), 500);
}

} // namespace
} // namespace ord
