// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "editor_accessible.h"

#include "editor_view.h"

#include <gtest/gtest.h>

#include <QGuiApplication>
#include <QQuickWindow>

using ord::EditorView;
using ord::Text;

namespace {

QStringList told; // by the editor, in order

void listen(QAccessibleEvent* event) {
    if (event->object() == nullptr || !event->object()->inherits("ord::EditorView")) {
        return;
    }
    switch (event->type()) {
    case QAccessible::TextInserted: {
        const auto* insert = static_cast<QAccessibleTextInsertEvent*>(event);
        told << QStringLiteral("+%1 %2").arg(insert->changePosition()).arg(insert->textInserted());
        break;
    }
    case QAccessible::TextRemoved: {
        const auto* remove = static_cast<QAccessibleTextRemoveEvent*>(event);
        told << QStringLiteral("-%1 %2").arg(remove->changePosition()).arg(remove->textRemoved());
        break;
    }
    case QAccessible::TextCaretMoved:
        told << QStringLiteral("at %1").arg(
            static_cast<QAccessibleTextCursorEvent*>(event)->cursorPosition());
        break;
    case QAccessible::TextSelectionChanged: {
        const auto* change = static_cast<QAccessibleTextSelectionEvent*>(event);
        told
            << QStringLiteral("%1 to %2").arg(change->selectionStart()).arg(change->selectionEnd());
        break;
    }
    default:
        break;
    }
}

class Reader : public testing::Test {
protected:
    void SetUp() override {
        ord::EditorAccessible::install();
        QAccessible::installUpdateHandler(listen);
        QAccessible::setActive(true);
        window.resize(400, 200);
        view = new EditorView(window.contentItem());
        view->start();
        view->setSize(QSizeF(400, 200));
        window.show();
        view->forceActiveFocus();
    }
    void TearDown() override {
        QAccessible::setActive(false);
        QAccessible::installUpdateHandler(nullptr);
    }
    void open(const char* text) {
        view->setText(Text(text));
        QCoreApplication::processEvents();
        told.clear();
    }
    void key(int code, Qt::KeyboardModifiers modifiers = Qt::NoModifier, const QString& text = {}) {
        QKeyEvent event(QEvent::KeyPress, code, modifiers, text);
        QCoreApplication::sendEvent(view, &event);
        QCoreApplication::processEvents();
    }
    QAccessibleInterface* all() const { return QAccessible::queryAccessibleInterface(view); }
    QAccessibleTextInterface* reader() const { return all()->textInterface(); }
    QString at(int offset, QAccessible::TextBoundaryType boundary) const {
        int start = -1;
        int end = -1;
        const QString text = reader()->textAtOffset(offset, boundary, &start, &end);
        return QStringLiteral("%1-%2 %3").arg(start).arg(end).arg(text);
    }

    QQuickWindow window;
    EditorView* view = nullptr; // owned by the window
};

} // namespace

TEST_F(Reader, IsATextThatCanBeEdited) {
    open("one");
    ASSERT_NE(all(), nullptr);
    EXPECT_EQ(all()->role(), QAccessible::EditableText);
    EXPECT_TRUE(all()->state().editable);
    EXPECT_TRUE(all()->state().multiLine);
    EXPECT_TRUE(all()->state().focusable);
    EXPECT_NE(all()->editableTextInterface(), nullptr);
}

TEST_F(Reader, ReadsPartsOfTheText) {
    open("One å😀 two.  Next bit.\nlast");
    EXPECT_EQ(reader()->characterCount(), 28);
    EXPECT_EQ(reader()->text(4, 7), QStringLiteral("å😀"));
    EXPECT_EQ(reader()->text(24, -1), QStringLiteral("last"));
    EXPECT_EQ(at(5, QAccessible::CharBoundary), QStringLiteral("5-7 😀"));
    EXPECT_EQ(at(0, QAccessible::WordBoundary), QStringLiteral("0-4 One "));
    EXPECT_EQ(at(3, QAccessible::WordBoundary), QStringLiteral("0-4 One "));
    EXPECT_EQ(at(9, QAccessible::WordBoundary), QStringLiteral("8-11 two"));
    EXPECT_EQ(at(15, QAccessible::SentenceBoundary), QStringLiteral("14-23 Next bit."));
    EXPECT_EQ(at(2, QAccessible::LineBoundary), QStringLiteral("0-24 One å😀 two.  Next bit.\n"));
    EXPECT_EQ(at(28, QAccessible::LineBoundary), QStringLiteral("24-28 last"));
    EXPECT_EQ(at(23, QAccessible::CharBoundary), QStringLiteral("23-24 \n"));
}

TEST_F(Reader, ReadsTheRowsOfALongLine) {
    view->setWrap(true);
    open("word word word word word word word word word word word word word word word word word\nx");
    const QString first = at(0, QAccessible::LineBoundary);
    EXPECT_LT(first.size(), 80);
    EXPECT_TRUE(first.startsWith(QStringLiteral("0-"))) << first.toStdString();
    EXPECT_EQ(at(0, QAccessible::ParagraphBoundary).size(), 90);
}

TEST_F(Reader, GoesToTheNextAndTheLastLine) {
    open("a\n\nb\n");
    int start = -1;
    int end = -1;
    EXPECT_EQ(reader()->textAfterOffset(0, QAccessible::LineBoundary, &start, &end), u"\n");
    EXPECT_EQ(start, 2);
    EXPECT_EQ(reader()->textBeforeOffset(2, QAccessible::LineBoundary, &start, &end), u"a\n");
    EXPECT_EQ(reader()->textBeforeOffset(0, QAccessible::LineBoundary, &start, &end), u"");
    EXPECT_EQ(at(5, QAccessible::LineBoundary), QStringLiteral("5-5 ")); // the empty last line
    EXPECT_EQ(reader()->textAfterOffset(5, QAccessible::LineBoundary, &start, &end), u"");
}

TEST_F(Reader, ReadsAnEmptyText) {
    open("");
    EXPECT_EQ(reader()->characterCount(), 0);
    EXPECT_EQ(at(0, QAccessible::CharBoundary), QStringLiteral("0-0 "));
    EXPECT_EQ(at(0, QAccessible::WordBoundary), QStringLiteral("0-0 "));
    EXPECT_EQ(at(0, QAccessible::LineBoundary), QStringLiteral("0-0 "));
    int start = -1;
    int end = -1;
    EXPECT_EQ(reader()->textBeforeOffset(0, QAccessible::CharBoundary, &start, &end), u"");
}

TEST_F(Reader, TellsWhatIsTyped) {
    open("å b");
    key(Qt::Key_X, Qt::NoModifier, QStringLiteral("x"));
    EXPECT_EQ(told, QStringList({QStringLiteral("+0 x"), QStringLiteral("at 1")}));
    told.clear();
    key(Qt::Key_Backspace);
    EXPECT_EQ(told, QStringList({QStringLiteral("-0 x"), QStringLiteral("at 0")}));
}

TEST_F(Reader, TellsWhereTheCaretGoesAndWhatIsSelected) {
    open("å b\nc");
    key(Qt::Key_Down);
    EXPECT_EQ(told, QStringList({QStringLiteral("at 4")}));
    told.clear();
    key(Qt::Key_Right, Qt::ShiftModifier);
    EXPECT_EQ(told, QStringList({QStringLiteral("at 5"), QStringLiteral("4 to 5")}));
    EXPECT_EQ(reader()->selectionCount(), 1);
    told.clear();
    key(Qt::Key_Left);
    EXPECT_EQ(told, QStringList({QStringLiteral("at 4"), QStringLiteral("4 to 4")}));
    EXPECT_EQ(reader()->selectionCount(), 0);
}

TEST_F(Reader, SetsCaretAndSelections) {
    open("å one two");
    reader()->setCursorPosition(2);
    EXPECT_EQ(view->caret(), 3U);
    EXPECT_EQ(reader()->cursorPosition(), 2);
    reader()->addSelection(2, 5);
    reader()->addSelection(6, 9);
    EXPECT_EQ(reader()->selectionCount(), 2);
    int start = -1;
    int end = -1;
    reader()->selection(1, &start, &end);
    EXPECT_EQ(std::pair(start, end), std::pair(6, 9));
    reader()->removeSelection(0);
    EXPECT_EQ(reader()->selectionCount(), 1);
    reader()->setSelection(0, 0, 1);
    reader()->selection(0, &start, &end);
    EXPECT_EQ(std::pair(start, end), std::pair(0, 1));
}

TEST_F(Reader, ChangesTheText) {
    open("å one two");
    QAccessibleEditableTextInterface* editable = all()->editableTextInterface();
    editable->replaceText(2, 5, QStringLiteral("1"));
    EXPECT_EQ(view->text().str(), "å 1 two");
    editable->insertText(0, QStringLiteral(">"));
    editable->deleteText(3, 5);
    EXPECT_EQ(view->text().str(), ">å two");
}

TEST_F(Reader, KnowsWhereCharactersAre) {
    open("ab\ncd");
    const QRect first = reader()->characterRect(0);
    const QRect second = reader()->characterRect(1);
    const QRect below = reader()->characterRect(3);
    EXPECT_GT(first.width(), 3);
    EXPECT_GT(second.left(), first.left());
    EXPECT_GT(below.top(), first.top());
    EXPECT_EQ(reader()->offsetAtPoint(second.center() - QPoint(2, 0)), 1);
    EXPECT_EQ(reader()->offsetAtPoint(QPoint(-500, -500)), -1);
}

TEST_F(Reader, DoesNotReadTheTextIfNobodyListens) {
    QAccessible::setActive(false);
    open("one");
    key(Qt::Key_X, Qt::NoModifier, QStringLiteral("x"));
    EXPECT_TRUE(told.isEmpty());
}
