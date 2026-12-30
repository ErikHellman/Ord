// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "document.h"
#include "hex_viewer.h"
#include "picture.h"
#include "picture_viewer.h"
#include "storage.h"

#include <QBuffer>
#include <QClipboard>
#include <QDeadlineTimer>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QQuickWindow>
#include <QtEndian>

#include <gtest/gtest.h>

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

QImage plain(int width, int height, Qt::GlobalColor color) {
    QImage image(width, height, QImage::Format_RGBA8888);
    image.fill(color);
    return image;
}

QByteArray png(const QImage& image) {
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "png");
    return buffer.data();
}

QByteArray number(quint32 value) {
    QByteArray bytes(4, 0);
    qToBigEndian(value, bytes.data());
    return bytes;
}

QByteArray chunk(const QByteArray& type, const QByteArray& content) {
    const QByteArray checked = type + content;
    return number(static_cast<quint32>(content.size())) + checked +
           number(0); // Ord makes the checksums again
}

QByteArray pixels_of(const QByteArray& file) {
    QByteArray all;
    for (qsizetype at = 8; at + 12 <= file.size();) {
        const auto length = qFromBigEndian<quint32>(file.data() + at);
        if (file.mid(at + 4, 4) == "IDAT") {
            all += file.mid(at + 8, length);
        }
        at += length + 12;
    }
    return all;
}

// Red, and then a blue square in its corner for 20 ms
QByteArray animated(quint32 plays) {
    const QByteArray first = png(plain(40, 30, Qt::red));
    const QByteArray second = png(plain(10, 10, Qt::blue));
    const auto frame = [](quint32 step, quint32 width, quint32 height, quint32 at) {
        return chunk("fcTL", number(step) + number(width) + number(height) + number(at) +
                                 number(at) + QByteArray("\0\x02\0\x64\0\0", 6));
    };
    return first.left(33) + chunk("acTL", number(2) + number(plays)) + frame(0, 40, 30, 0) +
           chunk("IDAT", pixels_of(first)) + frame(1, 10, 10, 5) +
           chunk("fdAT", number(2) + pixels_of(second)) + chunk("IEND", {});
}

class Pictures : public testing::Test {
protected:
    void SetUp() override {
        path = fs::path(testing::TempDir()) /
               (std::string("ord_picture_") +
                testing::UnitTest::GetInstance()->current_test_info()->name() + ".dat");
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        window.resize(600, 400);
        storage = std::make_unique<Storage>(fs::path(testing::TempDir()) / "ord_picture_recovery");
        document = std::make_unique<Document>(storage.get());
    }
    void TearDown() override {
        delete view;
        document.reset();
        storage.reset();
        fs::remove(path);
        QLocale::setDefault(QLocale::system());
    }
    void open(const QByteArray& bytes) {
        QFile file(QString::fromStdString(path.string()));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(bytes);
        file.close();
        document->open(path);
        ASSERT_TRUE(wait_for([&] { return document->loaded(); }));
    }
    void show(const QByteArray& bytes) {
        open(bytes);
        viewer = qobject_cast<PictureViewer*>(document->viewer());
        ASSERT_NE(viewer, nullptr);
        ASSERT_TRUE(wait_for([&] { return viewer->picture()->isReady(); }));
        view = new PictureView(window.contentItem());
        view->setSize({600, 400});
        view->setPicture(viewer->picture());
    }

    fs::path path;
    QQuickWindow window;
    std::unique_ptr<Storage> storage;
    std::unique_ptr<Document> document;
    PictureViewer* viewer = nullptr;
    PictureView* view = nullptr;
};

} // namespace

TEST_F(Pictures, OpenAtTheirActualSizeInTheMiddle) {
    show(png(plain(200, 100, Qt::red)));
    EXPECT_EQ(view->area(), QRectF(200, 150, 200, 100));
    EXPECT_EQ(view->zoomText(), u"100 %");
    EXPECT_EQ(viewer->format(), u"PNG");
    EXPECT_EQ(viewer->picture()->dimensions(), u"200 × 100");
    EXPECT_FALSE(document->modified());
}

TEST_F(Pictures, ALargeOneFits) {
    show(png(plain(2400, 400, Qt::red)));
    EXPECT_EQ(view->area(), QRectF(0, 150, 600, 100));
    EXPECT_EQ(view->zoomText(), u"25 %");
}

TEST_F(Pictures, TheZoomKeepsThePlaceBelowThePointer) {
    show(png(plain(600, 400, Qt::red)));
    view->zoomAt({150, 100}, 2);
    EXPECT_EQ(view->area(), QRectF(-150, -100, 1200, 800));
    view->moveBy({1000, 0}); // stops at the edge
    EXPECT_EQ(view->area(), QRectF(0, -100, 1200, 800));
    viewer->run(CommandId::ZoomReset);
    EXPECT_EQ(view->area(), QRectF(0, 0, 600, 400));
    view->zoomAt({10, 10}, 0.5); // smaller than the view: in the middle
    EXPECT_EQ(view->area(), QRectF(150, 100, 300, 200));
}

TEST_F(Pictures, AnimatedPngPlaysAndStops) {
    show(animated(1));
    const QImage& now = viewer->picture()->image();
    EXPECT_EQ(viewer->picture()->size(), QSizeF(40, 30));
    ASSERT_TRUE(wait_for([&] { return now.pixelColor(6, 6) == QColor(Qt::blue); }));
    EXPECT_EQ(now.pixelColor(20, 20), QColor(Qt::red)); // the first frame stays below
    EXPECT_EQ(now.pixelColor(4, 4), QColor(Qt::red));
}

TEST_F(Pictures, AnAnimationWithoutAnEndBeginsAgain) {
    show(animated(0));
    const QImage& now = viewer->picture()->image();
    for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(wait_for([&] { return now.pixelColor(6, 6) == QColor(Qt::blue); }));
        ASSERT_TRUE(wait_for([&] { return now.pixelColor(6, 6) == QColor(Qt::red); }));
    }
}

TEST_F(Pictures, ABrokenOneOpensInHexWithTheReason) {
    open(png(plain(200, 100, Qt::red)).left(50));
    ASSERT_TRUE(wait_for([&] { return document->showsHex(); }));
    EXPECT_FALSE(document->problem().isEmpty());
}

TEST_F(Pictures, CopyGivesThePicture) {
    show(png(plain(20, 10, Qt::green)));
    viewer->run(CommandId::Copy);
    EXPECT_EQ(QGuiApplication::clipboard()->image().size(), QSize(20, 10));
}

TEST_F(Pictures, ShowsTheFileThatAnotherProgramWrote) {
    show(png(plain(20, 10, Qt::green)));
    QFile file(QString::fromStdString(path.string()));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(png(plain(30, 10, Qt::green)));
    file.close();
    document->checkDisk();
    EXPECT_TRUE(wait_for([&] { return viewer->picture()->size() == QSizeF(30, 10); }));
}
