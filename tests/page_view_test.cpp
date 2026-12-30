// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/markdown.h"
#include "document.h"
#include "page_layout.h"
#include "page_preview.h"
#include "page_view.h"
#include "storage.h"
#include "theme.h"

#include <QClipboard>
#include <QDeadlineTimer>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QTcpServer>
#include <QTcpSocket>

#include <gtest/gtest.h>

#include <fstream>
#include <functional>

namespace fs = std::filesystem;
using namespace ord;
using State = PagePictures::State;

namespace {

bool wait_for(const std::function<bool()>& done, int most = 5000) {
    const QDeadlineTimer end(most);
    while (!done()) {
        if (end.hasExpired()) {
            return false;
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return true;
}

class PageViews : public testing::Test {
protected:
    void SetUp() override {
        folder = fs::path(testing::TempDir()) /
                 (std::string("ord_page_") +
                  testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::remove_all(folder);
        fs::create_directories(folder / "in");
        window.resize(700, 500);
    }
    void TearDown() override {
        delete view;
        document.reset();
        storage.reset();
        fs::remove_all(folder);
    }
    void picture(const fs::path& name, QSize size = {40, 20}) const {
        QImage image(size, QImage::Format_RGB32);
        image.fill(Qt::red);
        ASSERT_TRUE(image.save(QString::fromStdString((folder / name).string())));
    }
    void show(std::string_view text) {
        std::ofstream(folder / "in" / "a.md", std::ios::binary) << text;
        storage = std::make_unique<Storage>(folder / "recovery");
        document = std::make_unique<Document>(storage.get());
        document->open(folder / "in" / "a.md");
        ASSERT_TRUE(wait_for([&] { return document->loaded(); }));
        document->setPreviewMode(Document::PreviewOnly);
        page = qobject_cast<PagePreview*>(document->preview());
        ASSERT_NE(page, nullptr);
        view = new PageView(window.contentItem());
        view->setCodeFont(QStringLiteral("monospace"));
        view->setSize({700, 500});
        view->setPage(page);
        static_cast<QQmlParserStatus*>(view)->componentComplete();
        ASSERT_TRUE(wait_for([&] { return page->isReady(); }));
    }
    void key(int key) const {
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
        QCoreApplication::sendEvent(view, &press);
    }
    void click(QPointF at) const {
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, at, at, Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton,
                              Qt::NoModifier);
            QCoreApplication::sendEvent(view, &event);
        }
    }
    // The middle of the first line of a piece
    QPointF middle(std::size_t block, std::size_t piece = 0) const {
        const PageLayout::Piece& found = view->layout()->block(block).pieces[piece];
        const QRectF line = view->layout()->text(block, piece).lineAt(0).naturalTextRect();
        return QPointF(view->columnLeft(), view->topOf(block)) + found.at + line.center();
    }

    fs::path folder;
    std::unique_ptr<Storage> storage;
    std::unique_ptr<Document> document;
    PagePreview* page = nullptr;
    QQuickWindow window;
    PageView* view = nullptr;
};

std::string many(int count) {
    std::string text;
    for (int i = 0; i < count; ++i) {
        text += "## Part " + std::to_string(i) + "\n\nSome words here.\n\n";
    }
    return text;
}

} // namespace

TEST_F(PageViews, LeaveTheThemeOfTheAppAlone) {
    {
        const Theme theme(false);
        show("text\n");
        EXPECT_EQ(Theme::instance(), &theme);
        const Theme other(true);
        EXPECT_EQ(Theme::instance(), &theme);
    }
    EXPECT_EQ(Theme::instance(), nullptr);
}

// The view recognizes what it drew before by the number of a block.
TEST_F(PageViews, BlocksOfTwoPagesHaveDifferentNumbers) {
    const auto page_of = [](const char* text) {
        return std::make_shared<const Page>(read_markdown(text));
    };
    PageLayout one(page_of("# One"), nullptr, {}, 400, nullptr);
    PageLayout two(page_of("# Two"), nullptr, {}, 400, nullptr);
    EXPECT_NE(one.block(0).id, two.block(0).id);
}

TEST_F(PageViews, CopiesWhatIsSelected) {
    show("# One\n\ntext **bold**\n\n- item\n\n| a | b |\n|---|---|\n| 1 | 2 |\n");
    EXPECT_TRUE(page->run(CommandId::SelectAll));
    EXPECT_TRUE(page->run(CommandId::Copy));
    EXPECT_EQ(QGuiApplication::clipboard()->text(), u"One\n\ntext bold\nitem\n\na\tb\n1\t2");
}

TEST_F(PageViews, KeepsItsPlaceByTheLineOfTheText) {
    show(many(100));
    page->showLine(200);
    EXPECT_DOUBLE_EQ(page->topLine(), 200);
    EXPECT_NEAR(view->topOf(100), 0, 1); // the heading of part 50
    view->setSize({400, 500});
    EXPECT_NEAR(page->topLine(), 200, 0.01);
    key(Qt::Key_End);
    EXPECT_GT(page->topLine(), 350);
    EXPECT_NEAR(view->topOf(199) + view->layout()->height(199), 500, 1);
    key(Qt::Key_Home);
    EXPECT_EQ(page->topLine(), 0);
}

TEST_F(PageViews, LinksGoToHeadings) {
    show(many(100));
    EXPECT_TRUE(view->showAnchor(QStringLiteral("Part-30")));
    EXPECT_NEAR(view->topOf(60), 0, 1);
    EXPECT_FALSE(view->showAnchor(QStringLiteral("none")));
}

TEST_F(PageViews, AClickOpensALink) {
    show("[here](https://ord.example/a)\n\nplain\n");
    QString opened;
    QObject::connect(view, &PageView::linkOpened, view,
                     [&](const QString& target) { opened = target; });
    click(middle(1));
    EXPECT_TRUE(opened.isEmpty());
    click(middle(0));
    EXPECT_EQ(opened, u"https://ord.example/a");
}

TEST_F(PageViews, ATickDoesNotChangeTheText) {
    show("- [ ] one\n- [x] two\n");
    const std::string before = document->text().str();
    const PageLayout::Block& block = view->layout()->block(0);
    ASSERT_TRUE(block.task);
    const std::size_t shapes = block.shapes.size();
    click(QPointF(view->columnLeft(), view->topOf(0)) + block.task_area.center());
    EXPECT_GT(view->layout()->block(0).shapes.size(), shapes); // it has a mark now
    EXPECT_EQ(document->text().str(), before);
    EXPECT_FALSE(document->modified());
}

TEST_F(PageViews, PicturesOfTheFolderLoadAndOthersWait) {
    picture("in/own.png");
    picture("other.png");
    fs::create_symlink(folder / "other.png", folder / "in" / "link.png");
    show("![](own.png) ![](../other.png) ![](link.png)\n");
    PagePictures& pictures = page->pictures();
    ASSERT_TRUE(wait_for([&] {
        return pictures.get(QStringLiteral("own.png")).state == State::Ready &&
               pictures.get(QStringLiteral("link.png")).state == State::Blocked;
    }));
    EXPECT_EQ(pictures.get(QStringLiteral("../other.png")).state, State::Blocked);
    ASSERT_TRUE(wait_for([&] { return page->asksForPictures(); }));
    view->layout()->block(0);
    page->showPictures();
    EXPECT_FALSE(page->asksForPictures());
    EXPECT_TRUE(wait_for([&] {
        return pictures.get(QStringLiteral("../other.png")).state == State::Ready &&
               pictures.get(QStringLiteral("link.png")).state == State::Ready;
    }));
    EXPECT_EQ(view->layout()->block(0).pictures.size(), 3U);
}

TEST_F(PageViews, NoServerIsAskedBeforeTheUserAccepts) {
    picture("server.png");
    std::ifstream in(folder / "server.png", std::ios::binary);
    const std::string bytes{std::istreambuf_iterator(in), {}};
    QTcpServer server;
    ASSERT_TRUE(server.listen(QHostAddress::LocalHost));
    int calls = 0;
    QByteArray head;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        ++calls;
        QTcpSocket* socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            head += socket->readAll();
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: " +
                          QByteArray::number(qulonglong{bytes.size()}) +
                          "\r\nConnection: close\r\n\r\n" + QByteArray::fromStdString(bytes));
            socket->disconnectFromHost();
        });
    });
    const QString source = QStringLiteral("http://127.0.0.1:%1/a.png").arg(server.serverPort());
    show("![x](" + source.toStdString() + ")\n");
    ASSERT_TRUE(wait_for([&] { return page->asksForPictures(); }));
    EXPECT_FALSE(wait_for([&] { return calls > 0; }, 200));
    page->showPictures();
    ASSERT_TRUE(wait_for([&] { return page->pictures().get(source).state == State::Ready; }));
    EXPECT_EQ(calls, 1);
    EXPECT_FALSE(head.toLower().contains("cookie"));
    EXPECT_FALSE(head.toLower().contains("ord"));
}

TEST_F(PageViews, NeverMeansNoNotice) {
    show("![x](http://127.0.0.1:1/a.png)\n");
    ASSERT_TRUE(wait_for([&] { return page->asksForPictures(); }));
    page->setRemotePictures(1);
    EXPECT_FALSE(page->asksForPictures());
}

TEST_F(PageViews, ADiagramZoomsByItself) {
    show("text\n\n```mermaid\ngraph LR\n  a --> b --> c\n```\n\n```mermaid\nnothing\n```\n");
    const PageLayout::Block& block = view->layout()->block(1);
    ASSERT_NE(block.diagram, nullptr);
    EXPECT_EQ(view->layout()->block(2).diagram, nullptr); // code and a message
    EXPECT_GE(view->layout()->block(2).pieces.size(), 2U);
    const QPointF at = QPointF(view->columnLeft(), view->topOf(1)) + block.area.center();
    QHoverEvent hover(QEvent::HoverMove, at, at, at);
    QCoreApplication::sendEvent(view, &hover);
    EXPECT_EQ(view->diagramZoom(), 100);
    view->zoomDiagram(1);
    EXPECT_EQ(view->diagramZoom(), 125);
    view->zoomDiagram(0);
    EXPECT_EQ(view->diagramZoom(), 100);
    key(Qt::Key_Tab);
    key(Qt::Key_Plus);
    EXPECT_EQ(view->diagramZoom(), 125);
    key(Qt::Key_0);
    EXPECT_EQ(view->diagramZoom(), 100);
    view->copyCode();
    EXPECT_EQ(QGuiApplication::clipboard()->text(), u"graph LR\n  a --> b --> c");
}

TEST(PagePicturesTest, Names) {
    const fs::path folder = "/home/a/doc";
    const auto path = [&](const char* source) {
        return PagePictures::resolve(QString::fromUtf8(source), folder).toString();
    };
    EXPECT_EQ(path("b%20c.png?raw=true#x"), u"file:///home/a/doc/b c.png");
    EXPECT_EQ(path("../x.png"), u"file:///home/a/x.png");
    EXPECT_EQ(path("/x.png"), u"file:///x.png");
    EXPECT_EQ(path("//host/x.png"), u"https://host/x.png");
    EXPECT_TRUE(path("ftp://host/x.png").isEmpty());
    EXPECT_TRUE(path("#x").isEmpty());
}

TEST_F(PageViews, SayTheirTextToScreenReaders) {
    SpokenAccessible::install();
    show("# Title\n\nSome *text* here.\n\n3. three\n4. four\n\n- [x] ready\n\n| a | b "
         "|\n|---|---|\n| 1 "
         "| 2 |\n");
    EXPECT_EQ(view->spokenText().toStdString(), "Title\nSome text here.\n3. three\n4. four\n"
                                                "Done: ready\na\tb\n1\t2\n");
    EXPECT_EQ(view->spokenPlace(), 0);
    QAccessibleInterface* all = QAccessible::queryAccessibleInterface(view);
    ASSERT_NE(all, nullptr);
    ASSERT_NE(all->textInterface(), nullptr);
    int start = -1;
    int end = -1;
    EXPECT_EQ(all->textInterface()->textAtOffset(8, QAccessible::LineBoundary, &start, &end),
              u"Some text here.\n");
    EXPECT_EQ(all->textInterface()->text(0, 5), u"Title");
    EXPECT_EQ(all->textInterface()->text(-5, 9999).size(), view->spokenText().size());
    EXPECT_TRUE(all->state().readOnly);
    EXPECT_EQ(all->editableTextInterface(), nullptr);
}
