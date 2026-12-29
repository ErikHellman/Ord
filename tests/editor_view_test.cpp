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
    view->setCaretColor(Qt::white);
    view->setText({});
    EXPECT_EQ(ink(), 0);
    view->setText(Text("some text"));
    const int plain = ink();
    EXPECT_GT(plain, 50);
    EXPECT_EQ(view->drawnRevision(), view->revision());
    key(Qt::Key_A, Qt::ControlModifier);
    EXPECT_GT(ink(), plain * 2);
}

TEST_F(View, LoadsAFileThatArrivesLate) {
    std::promise<ord::LoadedFile> promise;
    view->open(promise.get_future());
    EXPECT_EQ(view->revision(), 0U);
    promise.set_value(Text("late"));
    for (int i = 0; i < 100 && view->revision() == 0; ++i) {
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 20);
    }
    EXPECT_EQ(text(), "late");
}

TEST_F(View, ShowsWhyAFileCannotBeRead) {
    std::promise<ord::LoadedFile> promise;
    promise.set_value(std::unexpected(std::make_error_code(std::errc::permission_denied)));
    view->open(promise.get_future());
    EXPECT_FALSE(view->error().isEmpty());
}

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    const QGuiApplication application(argc, argv);
    return RUN_ALL_TESTS();
}
