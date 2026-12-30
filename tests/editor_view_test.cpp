// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "editor_view.h"

#include <gtest/gtest.h>

#include <QClipboard>
#include <QEventLoop>
#include <QGuiApplication>
#include <QImage>
#include <QKeyEvent>
#include <QQuickWindow>
#include <QStyleHints>
#include <QWheelEvent>

using ord::EditorView;
using ord::Text;

namespace {

class View : public testing::Test {
protected:
    void SetUp() override {
        QGuiApplication::styleHints()->setCursorFlashTime(0);
        window.resize(400, 200);
        view = new EditorView(window.contentItem());
        view->start();
        view->setSize(QSizeF(400, 200));
        QMetaObject::invokeMethod(view, [this] { view->forceActiveFocus(); });
        window.show();
        window.requestActivate();
        view->forceActiveFocus();
    }

    void key(int code, Qt::KeyboardModifiers modifiers = Qt::NoModifier, const QString& text = {}) {
        QKeyEvent event(QEvent::KeyPress, code, modifiers, text);
        QCoreApplication::sendEvent(view, &event);
    }
    void type(const QString& text) {
        for (const QChar character : text) {
            key(0, Qt::NoModifier, QString(character));
        }
    }
    void rightClick(QPointF at) {
        QMouseEvent event(QEvent::MouseButtonPress, at, at, Qt::RightButton, Qt::RightButton,
                          Qt::NoModifier);
        QCoreApplication::sendEvent(view, &event);
    }
    void mouse(QEvent::Type kind, QPointF at, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        const Qt::MouseButtons held =
            kind == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
        QMouseEvent event(kind, at, at, Qt::LeftButton, held, modifiers);
        QCoreApplication::sendEvent(view, &event);
    }
    std::string text() const { return view->buffer().text().str(); }
    std::pair<std::size_t, std::size_t> selection() const {
        return {std::min(view->caret(), view->anchor()), std::max(view->caret(), view->anchor())};
    }
    double row(int line) const { return (line + 0.5) * view->lineHeight(); }

    QQuickWindow window;
    EditorView* view = nullptr; // owned by the window
};

} // namespace

TEST_F(View, IgnoresInputBeforeTheDocumentIsLoaded) {
    key(Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
    mouse(QEvent::MouseButtonPress, {5, 5});
    EXPECT_EQ(text(), "");
    EXPECT_EQ(view->revision(), 0U);
}

TEST_F(View, TheRightButtonKeepsASelectionUnderIt) {
    view->setText(Text("one two three"));
    QList<QPointF> wanted;
    QObject::connect(view, &EditorView::menuWanted, view,
                     [&](QPointF at) { wanted.push_back(at); });
    key(Qt::Key_Right, Qt::ShiftModifier | Qt::ControlModifier);
    const auto selected = selection();
    ASSERT_NE(selected.first, selected.second);
    rightClick(QPointF(view->width() - 5, row(0)));
    EXPECT_EQ(selection(), std::pair(std::size_t{13}, std::size_t{13}));

    key(Qt::Key_A, Qt::ControlModifier);
    rightClick(QPointF(view->width() - 5, row(0)));
    EXPECT_EQ(selection(), std::pair(std::size_t{0}, std::size_t{13}));
    key(Qt::Key_Menu);
    EXPECT_EQ(wanted.size(), 3);
}

TEST_F(View, TypesAndDeletes) {
    view->setText(Text("one\ntwo"));
    type(QStringLiteral("å€"));
    EXPECT_EQ(text(), "å€one\ntwo");
    key(Qt::Key_Return);
    EXPECT_EQ(text(), "å€\none\ntwo");
    key(Qt::Key_Backspace);
    key(Qt::Key_Backspace);
    EXPECT_EQ(text(), "åone\ntwo");
    key(Qt::Key_End);
    key(Qt::Key_Delete); // joins the lines
    EXPECT_EQ(text(), "åonetwo");
}

TEST_F(View, DeletesWholeGraphemes) {
    view->setText(Text("e\u0301👩‍👩‍👧x"));
    key(Qt::Key_End);
    key(Qt::Key_Left);
    key(Qt::Key_Backspace);
    EXPECT_EQ(text(), "e\u0301x");
    key(Qt::Key_Backspace);
    EXPECT_EQ(text(), "x");
}

TEST_F(View, TreatsWindowsLineBreakAsOne) {
    view->setText(Text("ab\r\ncd"));
    key(Qt::Key_End);
    EXPECT_EQ(view->caret(), 2U);
    key(Qt::Key_Right);
    EXPECT_EQ(view->caret(), 4U);
    key(Qt::Key_Backspace);
    EXPECT_EQ(text(), "abcd");
}

TEST_F(View, MovesVerticallyAndKeepsTheColumn) {
    view->setText(Text("abcdef\nab\nabcdef"));
    view->setCaret(5);
    key(Qt::Key_Down);
    EXPECT_EQ(view->caret(), 9U);
    key(Qt::Key_Down);
    EXPECT_EQ(view->caret(), 15U);
    key(Qt::Key_Down);
    EXPECT_EQ(view->caret(), 16U); // past the last line: end of the text
    key(Qt::Key_Home, Qt::ControlModifier);
    EXPECT_EQ(view->caret(), 0U);
}

TEST_F(View, SelectsWithKeysAndReplaces) {
    view->setText(Text("hello big world"));
    key(Qt::Key_Right, Qt::ControlModifier);
    EXPECT_EQ(view->caret(), 6U);
    key(Qt::Key_Right, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(selection(), std::pair(std::size_t{6}, std::size_t{10}));
    type(QStringLiteral("x"));
    EXPECT_EQ(text(), "hello xworld");
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(text(), "hello big world");
    key(Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(text(), "hello xworld");
}

TEST_F(View, CopiesCutsAndPastes) {
    view->setText(Text("a\nb"));
    key(Qt::Key_A, Qt::ControlModifier);
    key(Qt::Key_C, Qt::ControlModifier);
    EXPECT_EQ(QGuiApplication::clipboard()->text(), QStringLiteral("a\nb"));
    key(Qt::Key_X, Qt::ControlModifier);
    EXPECT_EQ(text(), "");
    key(Qt::Key_V, Qt::ControlModifier);
    key(Qt::Key_V, Qt::ControlModifier);
    EXPECT_EQ(text(), "a\nba\nb");
}

TEST_F(View, IgnoresControlCharactersAndShortcuts) {
    view->setText(Text(""));
    key(Qt::Key_B, Qt::ControlModifier, QStringLiteral("\x02"));
    key(Qt::Key_B, Qt::AltModifier, QStringLiteral("b"));
    key(Qt::Key_Escape, Qt::NoModifier, QStringLiteral("\x1b"));
    EXPECT_EQ(text(), "");
    key(Qt::Key_At, Qt::ControlModifier | Qt::AltModifier, QStringLiteral("@")); // AltGr
    EXPECT_EQ(text(), "@");
}

TEST_F(View, PlacesCaretAndSelectsWithTheMouse) {
    view->setText(Text("first line\nsecond line\n"));
    mouse(QEvent::MouseButtonPress, {0, row(1)});
    EXPECT_EQ(view->caret(), 11U);
    mouse(QEvent::MouseMove, {399, row(1)});
    mouse(QEvent::MouseButtonRelease, {399, row(1)});
    EXPECT_EQ(selection(), std::pair(std::size_t{11}, std::size_t{22}));
    mouse(QEvent::MouseMove, {0, row(0)}); // no button
    EXPECT_EQ(selection(), std::pair(std::size_t{11}, std::size_t{22}));

    mouse(QEvent::MouseButtonPress, {20, row(0)});
    mouse(QEvent::MouseButtonRelease, {20, row(0)});
    mouse(QEvent::MouseButtonDblClick, {20, row(0)});
    EXPECT_EQ(selection(), std::pair(std::size_t{0}, std::size_t{5}));
    mouse(QEvent::MouseButtonPress, {20, row(0)}); // third click
    EXPECT_EQ(selection(), std::pair(std::size_t{0}, std::size_t{11}));
}

TEST_F(View, ScrollsWithinTheText) {
    std::string lines;
    for (int i = 0; i < 1000; ++i) {
        lines += "line\n";
    }
    view->setText(Text(lines));
    const auto wheel = [this](QPoint pixels) {
        QWheelEvent event({10, 10}, {10, 10}, pixels, {}, Qt::NoButton, Qt::NoModifier,
                          Qt::ScrollUpdate, false);
        QCoreApplication::sendEvent(view, &event);
    };
    wheel({0, -55});
    EXPECT_EQ(view->scrollY(), 55);
    wheel({0, 500});
    EXPECT_EQ(view->scrollY(), 0);
    key(Qt::Key_End, Qt::ControlModifier);
    EXPECT_GT(view->scrollY(), 900 * view->lineHeight());
    wheel({0, -1'000'000});
    EXPECT_LE(view->scrollY(), 1003 * view->lineHeight() - 200);
    key(Qt::Key_Home, Qt::ControlModifier);
    EXPECT_EQ(view->scrollY(), 0);
}

TEST_F(View, HandlesInputMethodText) {
    view->setText(Text("ab"));
    view->setCaret(1);
    const auto compose = [this](const QString& preedit, const QString& commit) {
        QInputMethodEvent event(preedit, {});
        event.setCommitString(commit);
        QCoreApplication::sendEvent(view, &event);
    };
    const double start = view->inputMethodQuery(Qt::ImCursorRectangle).toRectF().x();
    compose(QStringLiteral("にほ"), {});
    EXPECT_EQ(text(), "ab"); // not in the document yet
    EXPECT_GT(view->inputMethodQuery(Qt::ImCursorRectangle).toRectF().x(), start);
    compose({}, QStringLiteral("日本"));
    EXPECT_EQ(text(), "a日本b");
    EXPECT_EQ(view->inputMethodQuery(Qt::ImCursorPosition).toInt(), 3);
    EXPECT_EQ(view->inputMethodQuery(Qt::ImSurroundingText).toString(), QStringLiteral("a日本b"));
}

TEST_F(View, DrawsTextSelectionAndNothingForAnEmptyFile) {
    const auto ink = [this] {
        const QImage image = window.grabWindow();
        int pixels = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                pixels += image.pixelColor(x, y) != QColor(Qt::white) ? 1 : 0;
            }
        }
        return pixels;
    };
    view->setProperty("caretColor", QColor(Qt::white));
    view->setText({});
    EXPECT_EQ(ink(), 0);
    view->setText(Text("some text"));
    const int plain = ink();
    EXPECT_GT(plain, 50);
    EXPECT_EQ(view->drawnRevision(), view->revision());
    key(Qt::Key_A, Qt::ControlModifier);
    EXPECT_GT(ink(), plain * 2);
}

namespace {

std::string numbered_lines(int count) {
    std::string lines;
    for (int i = 0; i < count; ++i) {
        lines += "line " + std::to_string(i) + "\n";
    }
    return lines;
}

} // namespace

TEST_F(View, WrapsLinesAndMovesByRows) {
    std::string words;
    for (int i = 0; i < 100; ++i) {
        words += "word ";
    }
    view->setText(Text(words + "\nlast"));
    view->setWrap(true);
    key(Qt::Key_Down);
    const std::size_t second_row = view->caret();
    EXPECT_GT(second_row, 10U);
    EXPECT_LT(second_row, 100U);
    key(Qt::Key_End);
    const std::size_t row_end = view->caret();
    EXPECT_GT(row_end, second_row);
    EXPECT_LE(row_end, 2 * second_row);
    key(Qt::Key_End); // stays
    EXPECT_EQ(view->caret(), row_end);
    key(Qt::Key_Home);
    EXPECT_EQ(view->caret(), second_row);
    key(Qt::Key_End, Qt::ControlModifier);
    EXPECT_EQ(view->caret(), words.size() + 5);
    key(Qt::Key_Up);
    EXPECT_LT(view->caret(), words.size());
    mouse(QEvent::MouseButtonPress, {0, 0});
    mouse(QEvent::MouseButtonRelease, {0, 0});
}

TEST_F(View, KeepsTheTopWhenWrappingChanges) {
    std::string lines;
    for (std::size_t i = 0; i < 300; ++i) {
        lines += std::to_string(i) + std::string(i % 7 * 30, 'x') + "\n";
    }
    view->setText(Text(lines));
    view->scrollTo(0, 120 * view->lineHeight());
    const auto top = [this] {
        mouse(QEvent::MouseButtonPress, {0, 1});
        mouse(QEvent::MouseButtonRelease, {0, 1});
        return view->text().line_of(view->caret());
    };
    EXPECT_EQ(top(), 120U);
    view->setWrap(true);
    EXPECT_EQ(top(), 120U);
    view->setWidth(250);
    EXPECT_EQ(top(), 120U);
    view->setWrap(false);
    EXPECT_EQ(top(), 120U);
}

TEST_F(View, ShowsAndEditsVeryLongLines) {
    std::string line;
    while (line.size() < 1'000'000) {
        line += "åäö {\"key\": 12345}, ";
    }
    view->setText(Text(line));
    window.grabWindow();
    key(Qt::Key_End, Qt::ControlModifier);
    type(QStringLiteral("!"));
    EXPECT_EQ(view->text().size(), line.size() + 1);
    key(Qt::Key_Up);
    EXPECT_LT(view->caret(), line.size());
    EXPECT_GT(view->caret(), line.size() - 200);
    // To the left over the edge between two parts, one character each.
    const std::size_t edge = ord::TextLayouts::part_size * 20;
    view->setCaret(edge + 10);
    for (int i = 0; i < 30; ++i) {
        const std::size_t before = view->caret();
        key(Qt::Key_Left);
        EXPECT_LT(view->caret(), before);
        EXPECT_GE(view->caret() + 2, before);
    }
    for (int i = 0; i < 30; ++i) {
        const std::size_t before = view->caret();
        key(Qt::Key_Right);
        EXPECT_GT(view->caret(), before);
        EXPECT_LE(view->caret(), before + 2);
    }
    // Down and up again through the rows of several parts.
    view->setCaret(edge);
    for (int i = 0; i < 400; ++i) {
        key(Qt::Key_Down);
    }
    EXPECT_GT(view->caret(), edge + ord::TextLayouts::part_size);
    for (int i = 0; i < 400; ++i) {
        key(Qt::Key_Up);
    }
    EXPECT_NEAR(static_cast<double>(view->caret()), static_cast<double>(edge), 60);
    window.grabWindow();
}

TEST_F(View, EditsWithSeveralCarets) {
    view->setText(Text("one\ntwo\nthree"));
    view->setSelections(
        {{.anchor = 0, .caret = 0}, {.anchor = 4, .caret = 4}, {.anchor = 8, .caret = 8}}, 2);
    type(QStringLiteral("- "));
    EXPECT_EQ(text(), "- one\n- two\n- three");
    key(Qt::Key_Right, Qt::ControlModifier | Qt::ShiftModifier);
    type(QStringLiteral("x"));
    EXPECT_EQ(text(), "- x\n- x\n- x");
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(text(), "- one\n- two\n- three");
    EXPECT_EQ(view->selections().size(), 3U);
    key(Qt::Key_Escape);
    EXPECT_EQ(view->selections().size(), 1U);
    key(Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(text(), "one\ntwo\nthree");
    EXPECT_EQ(view->selections().size(), 3U);
}

TEST_F(View, PastesOneLineForEachCaret) {
    view->setText(Text("a:\nb:"));
    view->setSelections({{.anchor = 2, .caret = 2}, {.anchor = 5, .caret = 5}}, 0);
    QGuiApplication::clipboard()->setText(QStringLiteral("1\r\n22"));
    key(Qt::Key_V, Qt::ControlModifier);
    EXPECT_EQ(text(), "a:1\nb:22");
    type(QStringLiteral("."));
    EXPECT_EQ(text(), "a:1.\nb:22.");
    key(Qt::Key_Backspace);
    key(Qt::Key_A, Qt::ControlModifier);
    key(Qt::Key_V, Qt::ControlModifier);
    EXPECT_EQ(text(), "1\n22");
}

TEST_F(View, JoinsCaretsThatMeet) {
    view->setText(Text("ab"));
    view->setSelections({{.anchor = 0, .caret = 0}, {.anchor = 1, .caret = 1}}, 1);
    key(Qt::Key_Backspace);
    EXPECT_EQ(text(), "b");
    EXPECT_EQ(view->selections().size(), 1U);
}

TEST_F(View, AddsAndRemovesCaretsWithTheMouse) {
    view->setText(Text("one\ntwo"));
    mouse(QEvent::MouseButtonPress, {0, row(0)});
    mouse(QEvent::MouseButtonRelease, {0, row(0)});
    mouse(QEvent::MouseButtonPress, {0, row(1)}, Qt::AltModifier);
    mouse(QEvent::MouseButtonRelease, {0, row(1)}, Qt::AltModifier);
    EXPECT_EQ(view->selections().size(), 2U);
    mouse(QEvent::MouseButtonPress, {0, row(1)}, Qt::AltModifier);
    mouse(QEvent::MouseButtonRelease, {0, row(1)}, Qt::AltModifier);
    EXPECT_EQ(view->selections().size(), 1U);
}

TEST_F(View, HomeGoesToTheTextAndThenToTheLine) {
    view->setText(Text("    code"));
    key(Qt::Key_End);
    key(Qt::Key_Home);
    EXPECT_EQ(view->caret(), 4U);
    key(Qt::Key_Home);
    EXPECT_EQ(view->caret(), 0U);
}

TEST_F(View, KeepsPlaceAndSelectionOfEachDocument) {
    ord::Document first;
    ord::Document second;
    first.create(Text(numbered_lines(500)));
    second.create(Text("other"));
    view->setDocument(&first);
    view->setCaret(3000);
    key(Qt::Key_Right, Qt::ShiftModifier);
    const double scroll = view->scrollY();
    EXPECT_GT(scroll, 0);
    view->setDocument(&second);
    EXPECT_EQ(view->caret(), 0U);
    EXPECT_EQ(view->scrollY(), 0);
    type(QStringLiteral("x"));
    view->setDocument(&first);
    EXPECT_EQ(selection(), std::pair(std::size_t{3000}, std::size_t{3001}));
    EXPECT_EQ(view->scrollY(), scroll);
    EXPECT_EQ(second.text().str(), "xother");
}

TEST_F(View, DrawsLineNumbersBesideTheText) {
    view->setText(Text(numbered_lines(5)));
    const auto ink_at_the_left = [this] {
        const QImage image = window.grabWindow();
        int pixels = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < static_cast<int>(view->textLeft()); ++x) {
                pixels += image.pixelColor(x, y) != QColor(Qt::white) ? 1 : 0;
            }
        }
        return pixels;
    };
    EXPECT_EQ(view->textLeft(), 0);
    view->setLineNumbers(true);
    EXPECT_GT(view->textLeft(), 20);
    EXPECT_GT(ink_at_the_left(), 20);
    mouse(QEvent::MouseButtonPress, {2, row(1)}); // selects the line
    mouse(QEvent::MouseButtonRelease, {2, row(1)});
    EXPECT_EQ(selection(), std::pair(std::size_t{7}, std::size_t{14}));
}

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) { // where CTest asks for the names
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    const QGuiApplication application(argc, argv);
    return RUN_ALL_TESTS();
}

TEST_F(View, IndentsWithTabAndReturn) {
    view->setText(Text("a {\n  b\n}"));
    view->setSelections({{.anchor = 7, .caret = 7}}, 0); // after "b"
    key(Qt::Key_Return);
    EXPECT_EQ(text(), "a {\n  b\n  \n}");
    key(Qt::Key_Tab); // two spaces, as in the text
    EXPECT_EQ(text(), "a {\n  b\n    \n}");
    key(Qt::Key_Backtab, Qt::ShiftModifier);
    EXPECT_EQ(text(), "a {\n  b\n  \n}");
    key(Qt::Key_Return, Qt::AltModifier);
    EXPECT_EQ(text(), "a {\n  b\n  \n\n}");
}

TEST_F(View, TogglesCommentsInOneStep) {
    view->setText(Text("a\nb\nc"));
    view->document()->setLanguage(*ord::language_by_id("python"));
    view->setSelections({{.anchor = 0, .caret = 3}}, 0);
    view->run(ord::CommandId::ToggleComment);
    EXPECT_EQ(text(), "# a\n# b\nc");
    EXPECT_EQ(selection(), std::pair(std::size_t{0}, std::size_t{7}));
    view->document()->undo();
    EXPECT_EQ(text(), "a\nb\nc");
    view->document()->redo();
    EXPECT_EQ(selection(), std::pair(std::size_t{0}, std::size_t{7}));
}

TEST_F(View, ChangesTheCase) {
    view->setText(Text("one straße, two"));
    view->setCaret(1);
    view->run(ord::CommandId::UpperCase);
    EXPECT_EQ(text(), "ONE straße, two");
    view->setSelections({{.anchor = 4, .caret = 11}, {.anchor = 13, .caret = 16}}, 0);
    view->run(ord::CommandId::UpperCase); // the first one gets longer in bytes or not
    EXPECT_EQ(text(), "ONE STRASSE, TWO");
    view->setSelections({{.anchor = 0, .caret = 16}}, 0);
    view->run(ord::CommandId::Capitalize);
    EXPECT_EQ(text(), "One Strasse, Two");
    EXPECT_EQ(selection(), std::pair(std::size_t{0}, std::size_t{16}));
}

TEST_F(View, AddsAndRemovesCaretsWithKeys) {
    view->setText(Text("abcd\na\nabcd\nabcd"));
    view->setCaret(3);
    const auto carets = [this] {
        std::vector<std::size_t> all;
        for (const ord::Selection& one : view->selections()) {
            all.push_back(one.caret);
        }
        return all;
    };
    using Places = std::vector<std::size_t>;
    view->run(ord::CommandId::AddCaretBelow);
    view->run(ord::CommandId::AddCaretBelow);
    EXPECT_EQ(carets(), (Places{3, 6, 10})); // the column stays, also after a short line
    view->run(ord::CommandId::AddCaretAbove);
    EXPECT_EQ(carets(), (Places{3, 6}));
    view->run(ord::CommandId::AddCaretAbove);
    view->run(ord::CommandId::AddCaretAbove); // no line there
    EXPECT_EQ(carets(), (Places{3}));

    view->run(ord::CommandId::MultiLine);
    key(Qt::Key_Down, Qt::ShiftModifier);
    EXPECT_EQ(view->caretCount(), 2);
    EXPECT_TRUE(view->multiLine());
    key(Qt::Key_Escape);
    EXPECT_EQ(view->caretCount(), 1);
    EXPECT_FALSE(view->multiLine());
}

TEST_F(View, SaysWhereTheCaretIs) {
    view->setText(Text("aå€b\nc"));
    view->setCaret(6);
    EXPECT_EQ(view->placeText(), QStringLiteral("Ln 1, Col 4"));
    view->setSelections({{.anchor = 1, .caret = 8}}, 0);
    EXPECT_EQ(view->placeText(), QStringLiteral("Ln 2, Sel 4"));
}

TEST_F(View, GoesToALine) {
    std::string lines;
    for (int i = 1; i <= 500; ++i) {
        lines += "åb " + std::to_string(i) + "\n";
    }
    view->setText(Text(lines));
    const ord::ViewState before = view->viewState();
    EXPECT_FALSE(view->goToLine(u"300:3").failed);
    EXPECT_EQ(view->placeText(), QStringLiteral("Ln 300, Col 3"));
    EXPECT_LT(view->scrollY(), 299 * view->lineHeight()); // not at the edge
    EXPECT_GT(view->scrollY() + 200, 301 * view->lineHeight());
    EXPECT_FALSE(view->goToLine(u"9999:9999").failed); // the last one
    EXPECT_EQ(view->caret(), lines.size());
    EXPECT_TRUE(view->goToLine(u"0").failed);
    EXPECT_TRUE(view->goToLine(u"x").failed);
    EXPECT_FALSE(view->goToLine(u"").failed);
    view->showState(before);
    EXPECT_EQ(view->caret(), 0U);
    EXPECT_EQ(view->scrollY(), 0);
}

TEST_F(View, KnowsListsInMarkdown) {
    ord::Document document;
    document.create(Text(""));
    document.setLanguage(*ord::language_by_id("markdown"));
    view->setDocument(&document);
    type(QStringLiteral("- a"));
    key(Qt::Key_Return);
    key(Qt::Key_Tab);
    type(QStringLiteral("b"));
    EXPECT_EQ(text(), "- a\n  - b");
    key(Qt::Key_Home);
    key(Qt::Key_Return);
    EXPECT_EQ(text(), "- a\n  \n  - b");
    view->setProperty("smartMarkdown", false);
    key(Qt::Key_End);
    key(Qt::Key_Return);
    EXPECT_EQ(text(), "- a\n  \n  - b\n  ");
    view->setDocument(nullptr);
}

TEST_F(View, MovesNothingWithoutMotion) {
    view->setProperty("matchColor", QColor(Qt::green));
    view->setText(Text("(a)\nb\nc"));
    const auto green = [this] {
        const QImage image = window.grabWindow();
        int count = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QColor color = image.pixelColor(x, y);
                count += color.green() > color.red() + 40 && color.green() > color.blue() + 40;
            }
        }
        return count;
    };
    view->setCaret(0); // next to a bracket
    EXPECT_GT(green(), 0);
    view->setMotion(0);
    view->setCaret(8);
    view->setCaret(0);
    EXPECT_EQ(green(), 0);
    view->goTo(2, 1);
    EXPECT_EQ(green(), 0);
    view->setMotion(1);
    view->goTo(3, 1);
    EXPECT_GT(green(), 0); // the line pulses
}

class Folds : public View {
protected:
    void SetUp() override {
        View::SetUp();
        view->setText(Text("{\n  \"a\": [\n    1,\n    2\n  ],\n  \"b\": 3\n}\n"));
        view->document()->setLanguage(*ord::language_by_id("json"));
    }
    void put(std::size_t line, std::size_t column) { // from 1
        view->goTo(line, column);
    }
    std::size_t line() const { return view->buffer().text().line_of(view->caret()) + 1; }
    std::size_t hidden() const { return view->foldedLines().count(); }
};

TEST_F(Folds, TheSmallestPartFoldsFirst) {
    put(3, 5);
    view->run(ord::CommandId::Fold);
    EXPECT_EQ(hidden(), 2U);
    EXPECT_EQ(line(), 2U); // the caret does not stay in a hidden line
    view->run(ord::CommandId::Fold);
    EXPECT_EQ(hidden(), 5U);
    EXPECT_EQ(line(), 1U);
    view->run(ord::CommandId::Unfold);
    EXPECT_EQ(hidden(), 2U);
    view->run(ord::CommandId::UnfoldAll);
    EXPECT_EQ(hidden(), 0U);
    view->run(ord::CommandId::FoldAll); // but not the outer object
    EXPECT_EQ(hidden(), 2U);
}

TEST_F(Folds, KeysPassOverHiddenLinesAndAPlaceInThemOpens) {
    put(2, 8);
    view->run(ord::CommandId::FoldAll);
    ASSERT_EQ(hidden(), 2U);
    key(Qt::Key_Down);
    EXPECT_EQ(line(), 5U);
    key(Qt::Key_Up);
    EXPECT_EQ(line(), 2U);
    key(Qt::Key_End);
    key(Qt::Key_Right);
    EXPECT_EQ(line(), 5U);
    key(Qt::Key_Left);
    EXPECT_EQ(line(), 2U);
    EXPECT_EQ(hidden(), 2U);
    put(4, 1); // as Go to Line and Find do
    EXPECT_EQ(hidden(), 0U);
}

TEST_F(Folds, EditsKeepOrOpenTheFold) {
    view->run(ord::CommandId::FoldAll);
    put(1, 2);
    key(Qt::Key_Return);
    EXPECT_EQ(hidden(), 2U);
    EXPECT_EQ(view->foldedLines().folds().front().first, 2U);
    const std::string before = text();
    key(Qt::Key_A, Qt::ControlModifier);
    key(Qt::Key_C, Qt::ControlModifier);
    EXPECT_EQ(QGuiApplication::clipboard()->text().toStdString(), before);
    view->document()->setLanguage(ord::plain_text());
    EXPECT_EQ(hidden(), 0U);
}

TEST_F(Folds, AClickInTheGutterFoldsAndOpens) {
    window.resize(400, 400);
    view->setSize(QSizeF(400, 400));
    for (const std::size_t wanted : {2U, 0U}) {
        bool done = false;
        for (double x = view->textLeft() - 1; x > 0 && !done; x -= 2) {
            mouse(QEvent::MouseButtonPress, {x, row(1)});
            mouse(QEvent::MouseButtonRelease, {x, row(1)});
            done = hidden() == wanted;
        }
        EXPECT_TRUE(done);
    }
}
