// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "document.h"
#include "pdf_text_look.h"
#include "pdf_view.h"
#include "storage.h"

#include <QDeadlineTimer>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <fstream>
#include <functional>

using namespace ord;
using namespace Qt::StringLiterals;
using Kind = PdfAnnotation::Kind;

namespace {

bool wait(const std::function<bool()>& done) {
    const QDeadlineTimer end(5000);
    while (!done() && !end.hasExpired()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return done();
}

std::string content(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

class PdfTools : public testing::Test {
protected:
    void SetUp() override {
        if (!std::filesystem::exists(ORD_PDFIUM)) {
            GTEST_SKIP() << "without PDFium";
        }
        Pdf::set_library(ORD_PDFIUM);
        window.resize(428, 600); // the widest page has 400 points
        view.setParentItem(window.contentItem());
        view.setSize(QSizeF(428, 600));
        static_cast<QQmlParserStatus&>(view).componentComplete();
        file = std::filesystem::path(folder.path().toStdString()) / "a.pdf";
        std::filesystem::copy_file(ORD_SAMPLES "/pdf/sample.pdf", file);
    }
    void open(PdfViewer& viewer) {
        view.setViewer(&viewer);
        marks = viewer.marks();
        ASSERT_TRUE(wait([&] { return viewer.isReady() && view.textOf(0) != nullptr; }));
        ASSERT_TRUE(wait([&] { return marks->shown().has_value(); }));
    }
    void mouse(QEvent::Type type, QPointF at, Qt::MouseButton button = Qt::LeftButton) {
        QMouseEvent event(type, at, view.mapToScene(at), view.mapToGlobal(at),
                          type == QEvent::MouseMove ? Qt::NoButton : button,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : button, {});
        QCoreApplication::sendEvent(&view, &event);
    }
    void click(QPointF at) {
        mouse(QEvent::MouseButtonPress, at);
        mouse(QEvent::MouseButtonRelease, at);
    }
    void drag(std::initializer_list<QPointF> points) {
        mouse(QEvent::MouseButtonPress, *points.begin());
        for (const QPointF each : points) {
            mouse(QEvent::MouseMove, each);
        }
        mouse(QEvent::MouseButtonRelease, *(points.end() - 1));
    }
    void press(int key, Qt::KeyboardModifiers modifiers = {}) {
        QKeyEvent event(QEvent::KeyPress, key, modifiers);
        QCoreApplication::sendEvent(&view, &event);
    }
    // The pages are as wide as their points here.
    QPointF at(double x, double y) const { return view.areaOf(0).topLeft() + QPointF(x, y); }

    QTemporaryDir folder;
    std::filesystem::path file;
    QQuickWindow window;
    PdfView view;
    PdfMarks* marks = nullptr;
};

} // namespace

TEST_F(PdfTools, ANoteOpensAsACard) {
    PdfViewer viewer(file);
    open(viewer);
    EXPECT_EQ(marks->count(), 0);
    viewer.run(CommandId::AddNote);
    EXPECT_TRUE(marks->isOpen());
    EXPECT_EQ(marks->tool(), PdfMarks::Note);
    click(at(100, 150));
    ASSERT_TRUE(marks->isCardOpen());
    EXPECT_EQ(marks->tool(), PdfMarks::NoTool); // one at a time
    EXPECT_FALSE(viewer.isModified());          // it is empty so far
    EXPECT_EQ(view.writingArea().center(), at(100, 150));
    marks->writeCard(u"Hej"_s);
    EXPECT_TRUE(viewer.isModified());
    click(at(20, 280)); // only closes the card
    EXPECT_FALSE(marks->isCardOpen());
    EXPECT_EQ(marks->count(), 1);
    EXPECT_TRUE(wait([&] { return viewer.shownEdit() == marks->edit() && view.isSharp(); }));

    click(at(100, 150));
    EXPECT_TRUE(marks->isCardOpen());
    EXPECT_EQ(marks->cardText(), "Hej"_L1);
    press(Qt::Key_Escape);
    EXPECT_FALSE(marks->isCardOpen());
    viewer.run(CommandId::Undo);
    EXPECT_EQ(marks->count(), 0);
    EXPECT_FALSE(viewer.isModified());
    viewer.run(CommandId::Redo);
    EXPECT_EQ(marks->all().front().text, "Hej");
}

TEST_F(PdfTools, WhatStaysEmptyDisappears) {
    PdfViewer viewer(file);
    open(viewer);
    viewer.run(CommandId::AddNote);
    click(at(100, 150));
    marks->writeCard(u"a"_s);
    marks->writeCard(u" "_s);
    press(Qt::Key_Escape);
    EXPECT_EQ(marks->count(), 0);
    viewer.run(CommandId::AddTextBox);
    click(at(100, 150));
    EXPECT_TRUE(marks->isTyping());
    press(Qt::Key_Escape);
    EXPECT_EQ(marks->count(), 0);
    EXPECT_FALSE(viewer.isModified());
    viewer.run(CommandId::Undo); // there is no step for them
    EXPECT_EQ(marks->count(), 0);
}

TEST_F(PdfTools, MarksTheSelectedTextOrWhatTheUserDragsOver) {
    PdfViewer viewer(file);
    open(viewer);
    const auto text = view.textOf(0);
    const Pdf::Rect first = text->areas.front();
    const double y = double{first.top + first.bottom} / 2;
    drag({at(double{first.left} + 1, y), at(double{first.left} + 30, y), at(195, y)});
    ASSERT_TRUE(view.hasSelection());
    viewer.run(CommandId::Highlight);
    ASSERT_TRUE(wait([&] { return marks->count() == 1; }));
    EXPECT_FALSE(view.hasSelection());
    EXPECT_EQ(marks->tool(), PdfMarks::NoTool);
    EXPECT_FALSE(marks->isOpen());

    marks->setColor(2);
    viewer.run(CommandId::Underline);
    EXPECT_EQ(marks->tool(), PdfMarks::Underline);
    drag({at(double{first.left} + 1, y), at(double{first.left} + 30, y), at(195, y)});
    ASSERT_TRUE(wait([&] { return marks->count() == 2; }));
    EXPECT_EQ(marks->tool(), PdfMarks::Underline); // it stays on
    EXPECT_EQ(marks->all()[1].kind, Kind::Underline);
    EXPECT_EQ(marks->all()[1].color(), PdfColor::Blue);

    // A click selects the one on top, and then it can have a note.
    viewer.run(CommandId::Underline);
    click(at(double{first.left} + 5, y));
    ASSERT_TRUE(marks->hasSelected());
    EXPECT_EQ(marks->selected()->kind, Kind::Underline);
    EXPECT_TRUE(marks->selectedName().startsWith("Blue underline, page 1"_L1));
    viewer.run(CommandId::AddNote);
    EXPECT_TRUE(marks->isCardOpen());
    marks->writeCard(u"why"_s);
    marks->closeCard();
    EXPECT_EQ(marks->all()[1].text, "why");
    marks->setColor(3);
    EXPECT_EQ(marks->all()[1].color(), PdfColor::Pink);
    press(Qt::Key_Delete);
    EXPECT_EQ(marks->count(), 1);
}

TEST_F(PdfTools, TextBoxesGrowWithTheirText) {
    PdfViewer viewer(file);
    open(viewer);
    viewer.run(CommandId::AddTextBox);
    drag({at(20, 100), at(60, 110), at(90, 115)});
    ASSERT_TRUE(marks->isTyping());
    const std::uint32_t id = marks->typingId();
    const Pdf::Rect before = marks->find(id)->area;
    EXPECT_NEAR(double{before.right - before.left}, 70, 0.1);
    marks->type(u"some words that need more than one line"_s);
    const Pdf::Rect after = marks->find(id)->area;
    EXPECT_GT(after.bottom - after.top, 2 * (before.bottom - before.top) - 10);
    // The pages do not show it below the field.
    EXPECT_TRUE(wait([&] { return viewer.shownEdit() == marks->edit(); }));
    press(Qt::Key_Escape);
    EXPECT_FALSE(marks->isTyping());
    EXPECT_TRUE(view.typedShows()); // until the page has it
    EXPECT_TRUE(wait([&] { return !view.typedShows(); }));
    ASSERT_EQ(marks->count(), 1);

    // The first click selected it already, so the next one goes on with the text.
    EXPECT_TRUE(marks->hasSelected());
    click(at(30, 110));
    EXPECT_TRUE(marks->isTyping());
    marks->endTyping();
    // The handle on the right side
    const QRectF area = view.areaOf(*marks->selected());
    drag({QPointF(area.right() + 4, area.center().y()),
          QPointF(area.right() + 34, area.center().y()),
          QPointF(area.right() + 64, area.center().y())});
    const Pdf::Rect wide = marks->find(id)->area;
    EXPECT_NEAR(double{wide.right - wide.left}, 130, 0.5);
    EXPECT_LT(wide.bottom - wide.top, after.bottom - after.top);
    marks->setTextSize(24);
    EXPECT_EQ(marks->find(id)->size, 24);
    viewer.run(CommandId::Undo);
    viewer.run(CommandId::Undo);
    EXPECT_NEAR(double{marks->find(id)->area.right}, double{after.right}, 0.01);
    viewer.run(CommandId::Undo);
    EXPECT_EQ(marks->count(), 0);
}

TEST_F(PdfTools, ThePenDrawsAndStaysOn) {
    PdfViewer viewer(file);
    open(viewer);
    viewer.run(CommandId::Pen);
    marks->setPenWidth(6);
    drag({at(30, 200), at(60, 240), at(90, 200)});
    click(at(120, 220)); // a dot
    EXPECT_EQ(marks->count(), 2);
    EXPECT_EQ(marks->tool(), PdfMarks::Pen);
    EXPECT_EQ(marks->all()[0].size, 6);
    press(Qt::Key_Escape);
    EXPECT_EQ(marks->tool(), PdfMarks::NoTool);
    EXPECT_FALSE(marks->isOpen());
    click(at(60, 205)); // inside of its rectangle, but far from the line
    EXPECT_FALSE(marks->hasSelected());
    click(at(32, 203));
    ASSERT_TRUE(marks->hasSelected());

    const Pdf::Rect before = marks->selected()->area;
    drag({at(32, 203), at(50, 190), at(52, 183)});
    EXPECT_NEAR(double{marks->selected()->area.left}, double{before.left} + 20, 0.1);
    EXPECT_NEAR(double{marks->selected()->area.top}, double{before.top} - 20, 0.1);
    press(Qt::Key_Left, Qt::ShiftModifier);
    EXPECT_NEAR(double{marks->selected()->area.left}, double{before.left} + 10, 0.1);
    for (int i = 0; i < 30; ++i) {
        press(Qt::Key_Left, Qt::ShiftModifier);
    }
    EXPECT_NEAR(double{marks->selected()->area.left}, 0, 0.01); // not over the edge
    viewer.run(CommandId::Undo);
    EXPECT_TRUE(wait([&] { return view.isSharp() && viewer.shownEdit() == marks->edit(); }));
}

TEST_F(PdfTools, OnlyASaveChangesTheFile) {
    const std::string before = content(file);
    PdfViewer viewer(file);
    open(viewer);
    viewer.run(CommandId::AddTextBox);
    click(at(50, 100));
    marks->type(u"Åsa"_s);
    EXPECT_FALSE(viewer.run(CommandId::Save)); // the document does it
    EXPECT_EQ(content(file), before);
    auto stamp = viewer.saver()(file, viewer.stamp());
    ASSERT_TRUE(stamp);
    viewer.saved(file);
    EXPECT_FALSE(viewer.isModified());
    EXPECT_TRUE(marks->isTyping()); // and the user goes on
    marks->type(u"Åsa och"_s);
    EXPECT_TRUE(viewer.isModified());
    marks->endTyping();
    EXPECT_TRUE(content(file).starts_with(before));

    PdfViewer again(file);
    ASSERT_TRUE(wait([&] { return again.marks()->count() == 1; }));
    EXPECT_EQ(again.marks()->all()[0].text, "Åsa");

    // Another program changes the file. The annotations stay, and the next save does not go
    // over it.
    std::ofstream(file, std::ios::app) << "\n";
    viewer.checkDisk();
    EXPECT_EQ(marks->all()[0].text, "Åsa och");
    stamp = viewer.saver()(file, viewer.stamp());
    ASSERT_FALSE(stamp);
    EXPECT_EQ(stamp.error().kind, SaveError::Kind::ChangedOnDisk);
    viewer.revert();
    EXPECT_TRUE(wait([&] { return marks->count() == 1 && !viewer.isModified(); }));
    EXPECT_EQ(marks->all()[0].text, "Åsa");
}

TEST_F(PdfTools, RevertKeepsTheAnnotationsIfTheFileIsNoPdf) {
    PdfViewer viewer(file);
    open(viewer);
    viewer.run(CommandId::Pen);
    click(at(120, 220));
    std::ofstream(file, std::ios::trunc) << "";
    viewer.revert();
    EXPECT_TRUE(wait([&] { return !viewer.isBusy(); }));
    EXPECT_EQ(marks->count(), 1);
    EXPECT_TRUE(viewer.isModified());
}

TEST_F(PdfTools, SaysWhyItDoesNotAnnotate) {
    PdfViewer viewer(ORD_SAMPLES "/pdf/signed.pdf");
    view.setViewer(&viewer);
    marks = viewer.marks();
    ASSERT_TRUE(wait([&] { return marks->limit().has_value(); }));
    EXPECT_TRUE(marks->isSigned());
    viewer.run(CommandId::Highlight);
    EXPECT_TRUE(marks->isOpen()); // the bar has the reason
    EXPECT_EQ(marks->tool(), PdfMarks::NoTool);
    EXPECT_FALSE(marks->reason().isEmpty());

    PdfViewer closed(ORD_SAMPLES "/pdf/no-copy.pdf");
    ASSERT_TRUE(wait([&] { return closed.marks()->limit().has_value(); }));
    EXPECT_EQ(closed.marks()->limit(), PdfLimit::Encrypted);
}

TEST_F(PdfTools, AnnotationsSurviveACrash) {
    const std::filesystem::path state = folder.path().toStdString();
    std::optional<RecoveryCopy> copy;
    std::string id;
    {
        Storage storage(state / "recovery");
        Document document(&storage);
        document.open(file);
        ASSERT_TRUE(wait([&] { return qobject_cast<PdfViewer*>(document.viewer()) != nullptr; }));
        auto* viewer = qobject_cast<PdfViewer*>(document.viewer());
        open(*viewer);
        viewer->run(CommandId::AddTextBox);
        click(at(50, 100));
        marks->type(u"not saved"_s);
        EXPECT_TRUE(document.modified());
        bool kept = false;
        document.keepRecovery([&](bool done) { kept = done; });
        ASSERT_TRUE(wait([&] { return kept; }));
        id = storage.recovery().ids().front();
        copy = storage.recovery().read(id);
        view.setViewer(nullptr);
    }
    ASSERT_TRUE(copy);
    EXPECT_TRUE(copy->is_bytes);
    Storage storage(state / "recovery");
    Document document(&storage);
    document.recover(id, *copy);
    EXPECT_TRUE(document.modified());
    auto* viewer = qobject_cast<PdfViewer*>(document.viewer());
    ASSERT_NE(viewer, nullptr);
    ASSERT_TRUE(wait([&] { return viewer->marks()->count() == 1; }));
    EXPECT_EQ(viewer->marks()->all()[0].text, "not saved");
    document.save();
    EXPECT_TRUE(wait([&] { return !document.modified(); }));
    EXPECT_NE(content(file).find("FreeText"), std::string::npos);
    EXPECT_TRUE(wait([&] { return storage.recovery().ids().empty(); }));
}

TEST(PdfTextLook, LinesDoNotDependOnTheZoom) {
    const BoxLook one = lay_out_box(u"one"_s, 12, 100);
    EXPECT_NEAR(double{one.height}, 6 + (12 * 1.15), 3);
    const BoxLook two = lay_out_box(u"one\ntwo"_s, 12, 100);
    EXPECT_NEAR(double{two.height - 6}, 2 * double{one.height - 6}, 0.2);
    EXPECT_GT(lay_out_box(u"a word after a word after a word"_s, 12, 60).height, two.height);
    EXPECT_TRUE(one.look.shapes.contains(" m\n"));
    EXPECT_TRUE(one.look.shapes.ends_with("f\n"));
    EXPECT_TRUE(lay_out_box({}, 12, 100).look.shapes.empty());
}
