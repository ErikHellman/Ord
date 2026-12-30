// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "document.h"
#include "large_file.h"
#include "large_view.h"
#include "storage.h"

#include <QClipboard>
#include <QDeadlineTimer>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQuickWindow>

#include <gtest/gtest.h>

#include <fstream>
#include <functional>

namespace fs = std::filesystem;
using namespace ord;

namespace {

bool wait_for(const std::function<bool()>& done) {
    const QDeadlineTimer end(5000);
    while (!done()) {
        if (end.hasExpired()) {
            return false;
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return true;
}

class LargeViews : public testing::Test {
protected:
    void SetUp() override {
        path = fs::path(testing::TempDir()) /
               (std::string("ord_view_") +
                testing::UnitTest::GetInstance()->current_test_info()->name());
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        window.resize(600, 400);
    }
    void TearDown() override {
        delete view;
        file.reset();
        fs::remove(path);
        QLocale::setDefault(QLocale::system());
    }

    void append(std::string_view text) const {
        std::ofstream(path, std::ios::binary | std::ios::app) << text;
    }
    // Lines "line 0" and so on
    void show(int lines) {
        std::string text;
        for (int i = 0; i < lines; ++i) {
            text += "line " + std::to_string(i) + "\n";
        }
        show(text);
    }
    void show(const std::string& text) {
        fs::remove(path);
        append(text);
        file = std::make_unique<LargeFile>(path, std::move(*LargeText::open(path)), false);
        view = new LargeView(window.contentItem());
        QFont font(QStringLiteral("monospace"));
        font.setPixelSize(14);
        view->setFont(font);
        view->setSize({600, 400});
        view->setFile(file.get());
        static_cast<QQmlParserStatus*>(view)->componentComplete();
        EXPECT_TRUE(wait_for([&] { return file->text()->counted() == file->text()->size(); }));
        QCoreApplication::processEvents();
    }
    void press(int key, Qt::KeyboardModifiers modifiers = {}) {
        QKeyEvent event(QEvent::KeyPress, key, modifiers);
        QCoreApplication::sendEvent(view, &event);
    }
    std::string caretLine() const {
        return file->text()->line(file->text()->line_start(view->caret())).text;
    }

    fs::path path;
    QQuickWindow window;
    std::unique_ptr<LargeFile> file;
    LargeView* view = nullptr;
};

} // namespace

TEST_F(LargeViews, ShowsLinesFromBothEnds) {
    show(100'000);
    EXPECT_EQ(view->shownLines().front(), u"line 0");
    EXPECT_FALSE(view->atEnd());
    view->scrollToPart(1);
    EXPECT_TRUE(view->atEnd());
    EXPECT_TRUE(view->shownLines().contains(u"line 99999"));
    view->scrollToPart(0);
    EXPECT_EQ(view->shownLines().front(), u"line 0");
    EXPECT_EQ(view->scrollPosition(), 0);
}

TEST_F(LargeViews, ScrollsOverAllLinesOneByOne) {
    show(3000);
    const QString last = QStringLiteral("line 2999");
    QString first = view->shownLines().front();
    int steps = 0;
    while (!view->atEnd() && steps < 10'000) {
        view->scrollBy(0, 40);
        ++steps;
        const QString now = view->shownLines().front();
        const int moved = now.sliced(5).toInt() - first.sliced(5).toInt();
        ASSERT_TRUE(moved >= 0 && moved <= 4) << moved;
        first = now;
    }
    EXPECT_TRUE(view->shownLines().contains(last));
    for (; steps > 0; --steps) {
        view->scrollBy(0, -40);
    }
    EXPECT_EQ(view->shownLines().front(), u"line 0");
}

TEST_F(LargeViews, MovesTheCaretAndSelects) {
    show(50'000);
    press(Qt::Key_Down);
    press(Qt::Key_Down);
    press(Qt::Key_End);
    EXPECT_EQ(caretLine(), "line 2");
    EXPECT_EQ(view->place(), u"Ln 3, Col 7");
    press(Qt::Key_Right);
    EXPECT_EQ(caretLine(), "line 3");
    press(Qt::Key_Left);
    press(Qt::Key_Left);
    EXPECT_EQ(view->place(), u"Ln 3, Col 6");
    press(Qt::Key_End, Qt::ControlModifier);
    EXPECT_EQ(view->caret(), file->text()->size());
    EXPECT_TRUE(view->atEnd());
    press(Qt::Key_Up, Qt::ShiftModifier);
    EXPECT_EQ(caretLine(), "line 49999");
    file->run(CommandId::Copy);
    EXPECT_EQ(QGuiApplication::clipboard()->text(), u"line 49999\n");
    press(Qt::Key_Home, Qt::ControlModifier);
    EXPECT_EQ(view->shownLines().front(), u"line 0");
    press(Qt::Key_PageDown);
    EXPECT_GT(view->caret(), 0U);
}

TEST_F(LargeViews, GoesToALine) {
    show(200'000);
    EXPECT_FALSE(file->goToLine(u"150001").failed);
    EXPECT_EQ(caretLine(), "line 150000");
    EXPECT_TRUE(view->shownLines().contains(u"line 150000"));
    EXPECT_TRUE(file->goToLine(u"x").failed);
}

TEST_F(LargeViews, StaysAtTheEndOfAFileThatGrows) {
    show(5000);
    append("more\n");
    file->look();
    EXPECT_TRUE(wait_for([&] { return file->text()->line_breaks() == 5001; }));
    EXPECT_EQ(view->shownLines().front(), u"line 0"); // not at the end, so it stays
    view->scrollToPart(1);
    append("last\n");
    EXPECT_TRUE(wait_for([&] { return view->shownLines().contains(u"last"); }));
    fs::remove(path);
    append("new log\n");
    EXPECT_TRUE(wait_for([&] { return view->shownLines().contains(u"new log"); }));
    EXPECT_FALSE(view->shownLines().contains(u"last"));
}

TEST_F(LargeViews, ShowsOnlyLinesThatMatch) {
    show(100'000);
    LargeFind* find = file->find();
    find->openBar();
    find->setText(QStringLiteral("77$"));
    find->setRegex(true);
    ASSERT_TRUE(wait_for([&] { return !find->busy() && !find->matches().empty(); }));
    EXPECT_EQ(find->status(), u"1 of 1,000");
    EXPECT_EQ(caretLine(), "line 77");
    find->setOnlyMatches(true);
    EXPECT_EQ(view->shownLines().value(0), u"line 77");
    EXPECT_EQ(view->shownLines().value(1), u"line 177");
    view->scrollToPart(1);
    EXPECT_TRUE(view->shownLines().contains(u"line 99977"));
    append("line 77\n");
    EXPECT_TRUE(wait_for([&] { return find->matches().size() == 1001; }));
    find->next();
    find->next();
    EXPECT_EQ(find->status(), u"3 of 1,001");
    find->close();
    EXPECT_EQ(view->shownLines().contains(u"line 278"), true);
}

TEST_F(LargeViews, KeepsItsPlaceForTheNextView) {
    show(10'000);
    view->scrollToPart(0.5);
    const QStringList before = view->shownLines();
    view->setFile(nullptr);
    view->setFile(file.get());
    EXPECT_EQ(view->shownLines(), before);
    view->scrollToPart(1);
    view->setFile(nullptr);
    append("while nobody looks\n");
    file->look();
    ASSERT_TRUE(wait_for([&] { return file->text()->line_breaks() == 10'001; }));
    view->setFile(file.get());
    EXPECT_TRUE(view->shownLines().contains(u"while nobody looks"));
}

TEST_F(LargeViews, FindWithoutAMatchDoesNotScroll) {
    show(10'000);
    view->scrollToPart(1);
    const QStringList before = view->shownLines();
    file->find()->openBar();
    file->find()->setText(QStringLiteral("nothing like this"));
    ASSERT_TRUE(wait_for([&] { return !file->find()->busy(); }));
    EXPECT_EQ(view->shownLines(), before);
}

TEST_F(LargeViews, WrapsLongLinesAndCutsVeryLongOnes) {
    show(std::string(5000, 'a') + "\n" + std::string(50'000, 'b') + "\nend\n");
    view->setWrap(true);
    EXPECT_EQ(view->shownLines().size(), 1); // more than one screen
    view->scrollToPart(1);
    EXPECT_TRUE(view->shownLines().contains(u"end"));
    const QStringList lines = view->shownLines();
    const auto cut =
        std::ranges::find_if(lines, [](const QString& line) { return line.startsWith(u'b'); });
    ASSERT_NE(cut, lines.end());
    EXPECT_TRUE(cut->endsWith(u"b …"));
}

TEST_F(LargeViews, ADocumentGoesFromTheViewerToTheEditor) {
    append("one\ntwo\n");
    Storage storage;
    Document document(&storage);
    document.openReadOnly(path);
    ASSERT_NE(document.viewer(), nullptr);
    EXPECT_TRUE(document.loaded());
    EXPECT_FALSE(document.unused());
    EXPECT_TRUE(document.text().empty());
    document.editLarge();
    EXPECT_EQ(document.viewer(), nullptr);
    EXPECT_TRUE(wait_for([&] { return document.loaded(); }));
    EXPECT_EQ(document.text().substr(0, 100), "one\ntwo\n");
    EXPECT_FALSE(document.modified());
}

TEST_F(LargeViews, SayTheLineOfTheCaret) {
    show(1000);
    view->setCaret(9); // in the second line
    EXPECT_EQ(view->caretLine(), u"line 1");
    EXPECT_EQ(view->spokenPlace(), 9);
    EXPECT_TRUE(view->spokenText().startsWith(QStringLiteral("line 0\nline 1\n")));
}
