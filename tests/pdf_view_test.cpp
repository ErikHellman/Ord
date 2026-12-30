// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "pdf_view.h"

#include <QClipboard>
#include <QDeadlineTimer>
#include <QGuiApplication>
#include <QQuickWindow>

#include <gtest/gtest.h>

#include <functional>

using namespace ord;
using namespace Qt::StringLiterals;

namespace {

bool wait(const std::function<bool()>& done) {
    const QDeadlineTimer end(5000);
    while (!done() && !end.hasExpired()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return done();
}

class PdfViews : public testing::Test {
protected:
    void SetUp() override {
        if (!std::filesystem::exists(ORD_PDFIUM)) {
            GTEST_SKIP() << "without PDFium";
        }
        Pdf::set_library(ORD_PDFIUM);
        window.resize(428, 600); // the widest page has 400 points
        view.setParentItem(window.contentItem());
        view.setSize(QSizeF(428, 600));
        // As QML does
        static_cast<QQmlParserStatus&>(view).componentComplete();
    }
    void open(PdfViewer& viewer) {
        view.setViewer(&viewer);
        ASSERT_TRUE(wait([&] { return viewer.isReady(); }));
        ASSERT_TRUE(wait([&] { return view.textOf(0) != nullptr; }));
    }
    QQuickWindow window;
    PdfView view;
};

} // namespace

TEST_F(PdfViews, PagesFitAndZoomStaysBelowThePointer) {
    PdfViewer viewer(ORD_SAMPLES "/pdf/sample.pdf");
    open(viewer);
    EXPECT_EQ(viewer.pages(), 3);
    EXPECT_EQ(view.areaOf(2).width(), 400);
    EXPECT_EQ(view.areaOf(0), QRectF(114, 12, 200, 300)); // in the middle
    EXPECT_EQ(view.areaOf(1).top(), 324);
    EXPECT_TRUE(wait([&] { return view.isSharp(); }));

    const QPointF point(200, 400);
    const auto inside = [&] {
        const QRectF area = view.areaOf(1);
        return QPointF((point.x() - area.left()) / area.width(),
                       (point.y() - area.top()) / area.height());
    };
    const QPointF before = inside();
    view.zoomAt(point, 3);
    EXPECT_NEAR(inside().x(), before.x(), 0.01);
    EXPECT_NEAR(inside().y(), before.y(), 0.01);
    EXPECT_NEAR(view.areaOf(2).width(), 1200, 1);
    EXPECT_TRUE(wait([&] { return view.isSharp(); }));
    viewer.run(CommandId::ZoomReset);
    EXPECT_EQ(view.areaOf(2).width(), 400);
}

TEST_F(PdfViews, KeepsPlaces) {
    PdfViewer viewer(ORD_SAMPLES "/pdf/sample.pdf");
    open(viewer);
    view.zoomAt({0, 0}, 2);
    EXPECT_FALSE(viewer.goToLine(u"3").failed);
    EXPECT_EQ(viewer.currentPage(), 3);
    EXPECT_TRUE(viewer.goToLine(u"4").failed);
    const auto place = viewer.placeToKeep();
    ASSERT_TRUE(place);
    PdfViewer again(ORD_SAMPLES "/pdf/sample.pdf");
    again.returnTo(*place);
    view.setViewer(&again);
    ASSERT_TRUE(wait([&] { return again.isReady(); }));
    EXPECT_EQ(again.currentPage(), 3);
    EXPECT_NEAR(again.position().zoom, 2, 0.001);
}

TEST_F(PdfViews, FindsInAllPages) {
    PdfViewer viewer(ORD_SAMPLES "/pdf/sample.pdf");
    open(viewer);
    PdfFind& find = *viewer.find();
    const auto count = [&] {
        EXPECT_TRUE(wait([&] { return !find.status().contains(u"…"); }));
        return find.matches().size();
    };
    viewer.run(CommandId::Find);
    find.setText(u"hello"_s);
    EXPECT_EQ(count(), 3U);
    EXPECT_EQ(find.status(), "1 of 3"_L1);
    find.previous();
    EXPECT_EQ(find.status(), "3 of 3"_L1);
    EXPECT_EQ(find.matches()[2].range.page, 2);
    find.setWords(true);
    EXPECT_EQ(count(), 2U);
    find.setMatchCase(true);
    EXPECT_EQ(count(), 1U);
    find.setRegex(true);
    find.setText(u"[Hh]ello|World"_s);
    EXPECT_EQ(count(), 3U);
    find.setText(u"("_s);
    EXPECT_TRUE(find.failed());
    find.setRegex(false);
    find.setText(u"nothing \\E here"_s);
    EXPECT_EQ(count(), 0U);
    EXPECT_EQ(find.status(), "Not found"_L1);

    PdfViewer empty(ORD_SAMPLES "/pdf/empty.pdf");
    ASSERT_TRUE(wait([&] { return empty.isReady(); }));
    empty.find()->openBar();
    empty.find()->setText(u"a"_s);
    EXPECT_TRUE(wait([&] { return empty.find()->status() == "No text to find"_L1; }));
}

TEST_F(PdfViews, CopiesIfItMay) {
    QGuiApplication::clipboard()->setText(u"before"_s);
    PdfViewer viewer(ORD_SAMPLES "/pdf/sample.pdf");
    open(viewer);
    viewer.run(CommandId::SelectAll);
    viewer.run(CommandId::Copy);
    ASSERT_TRUE(wait([] { return QGuiApplication::clipboard()->text() != "before"_L1; }));
    const QString text = QGuiApplication::clipboard()->text();
    EXPECT_TRUE(text.startsWith("Hello World"_L1));
    EXPECT_TRUE(text.contains("\nTurned page\nhello again"_L1)) << text.toStdString();

    PdfViewer closed(ORD_SAMPLES "/pdf/no-copy.pdf");
    open(closed);
    bool refused = false;
    QObject::connect(&view, &PdfView::copyRefused, &view, [&] { refused = true; });
    closed.run(CommandId::SelectAll);
    closed.run(CommandId::Copy);
    EXPECT_TRUE(refused);
    EXPECT_FALSE(view.hasSelection());
}

TEST_F(PdfViews, AsksForThePassword) {
    PdfViewer viewer(ORD_SAMPLES "/pdf/locked.pdf");
    ASSERT_TRUE(wait([&] { return viewer.isLocked(); }));
    EXPECT_FALSE(viewer.wrongPassword());
    viewer.unlock(u"no"_s);
    ASSERT_TRUE(wait([&] { return viewer.wrongPassword(); }));
    viewer.unlock(u"sesame"_s);
    ASSERT_TRUE(wait([&] { return viewer.isReady(); }));
    EXPECT_FALSE(viewer.isLocked());
}
