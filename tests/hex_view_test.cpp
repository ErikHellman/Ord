// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "document.h"
#include "hex_view.h"
#include "storage.h"

#include <QClipboard>
#include <QDeadlineTimer>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQuickWindow>

#include <gtest/gtest.h>

#include <fstream>
#include <functional>

namespace fs = std::filesystem;
using namespace ord;

namespace {

using Column = HexViewer::Column;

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

class HexViews : public testing::Test {
protected:
    void SetUp() override {
        path = fs::path(testing::TempDir()) /
               (std::string("ord_hex_") +
                testing::UnitTest::GetInstance()->current_test_info()->name());
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        window.resize(900, 400);
    }
    void TearDown() override {
        delete view;
        document.reset();
        storage.reset();
        fs::remove(path);
        QLocale::setDefault(QLocale::system());
    }

    void put(std::string_view bytes) const {
        std::ofstream(path, std::ios::binary | std::ios::trunc) << bytes;
    }
    std::string content() const {
        std::ifstream in(path, std::ios::binary);
        return {std::istreambuf_iterator(in), {}};
    }
    void open(std::string_view bytes) {
        put(bytes);
        storage = std::make_unique<Storage>(fs::path(testing::TempDir()) / "ord_hex_recovery");
        document = std::make_unique<Document>(storage.get());
        document->open(path);
        ASSERT_TRUE(wait_for([&] { return document->loaded(); }));
    }
    void show(std::string_view bytes) {
        open(bytes);
        if (!document->showsHex()) {
            document->showHex(true);
        }
        file = qobject_cast<HexViewer*>(document->viewer());
        ASSERT_NE(file, nullptr);
        view = new HexView(window.contentItem());
        QFont font(QStringLiteral("monospace"));
        font.setPixelSize(14);
        view->setFont(font);
        // A computer without a monospaced font has wider characters.
        character = QFontMetricsF(font).horizontalAdvance(u'0');
        view->setSize({(100 * character) + 20, 400});
        view->setFile(file);
        static_cast<QQmlParserStatus*>(view)->componentComplete();
    }
    void press(int key, Qt::KeyboardModifiers modifiers = {}, const QString& text = {}) {
        QKeyEvent event(QEvent::KeyPress, key, modifiers, text);
        QCoreApplication::sendEvent(view, &event);
    }
    void type(const QString& text) {
        for (const QChar letter : text) {
            press(0, {}, letter);
        }
    }
    void mouse(QEvent::Type type, QPointF at, Qt::KeyboardModifiers modifiers = {}) {
        QMouseEvent event(type, at, view->mapToGlobal(at), Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
                          modifiers);
        QCoreApplication::sendEvent(view, &event);
    }
    static QString copied() { return QGuiApplication::clipboard()->text(); }

    fs::path path;
    QQuickWindow window;
    std::unique_ptr<Storage> storage;
    std::unique_ptr<Document> document;
    HexViewer* file = nullptr;
    double character = 0;
    HexView* view = nullptr;
};

std::string many(std::size_t count) {
    std::string bytes(count, '\0');
    for (std::size_t i = 0; i < count; ++i) {
        bytes[i] = static_cast<char>(i * 7 % 251);
    }
    return bytes;
}

} // namespace

TEST_F(HexViews, AFileThatIsNoTextOpensInHex) {
    open(many(1000));
    EXPECT_TRUE(document->showsHex());
    EXPECT_FALSE(document->modified());
}

TEST_F(HexViews, ATextGoesToHexAndBack) {
    open("Hello\n");
    EXPECT_FALSE(document->showsHex());
    document->showHex(true);
    EXPECT_TRUE(document->showsHex());
    document->showHex(false);
    ASSERT_TRUE(wait_for([&] { return document->loaded(); }));
    EXPECT_FALSE(document->showsHex());
    EXPECT_EQ(document->text().str(), "Hello\n");
    EXPECT_FALSE(document->modified());
}

TEST_F(HexViews, TheKeysMoveAndSelect) {
    show(many(10'000));
    ASSERT_EQ(view->bytesInRow(), 16);
    press(Qt::Key_Right);
    press(Qt::Key_Down);
    EXPECT_EQ(file->caret(), 17U);
    press(Qt::Key_Up);
    press(Qt::Key_Up); // stays in the first row
    EXPECT_EQ(file->caret(), 1U);
    press(Qt::Key_End, Qt::ShiftModifier);
    EXPECT_EQ(file->selected(), std::pair(std::uint64_t{1}, std::uint64_t{15}));
    EXPECT_EQ(file->selectionText(), u"15 bytes");
    press(Qt::Key_End, Qt::ControlModifier);
    EXPECT_EQ(file->caret(), 9999U);
    EXPECT_EQ(file->place(), u"0x270F (9,999)");
    EXPECT_GT(view->topRow(), 500U);
    press(Qt::Key_Down);
    EXPECT_EQ(file->caret(), 9999U);
    press(Qt::Key_Home, Qt::ControlModifier);
    EXPECT_EQ(view->topRow(), 0U);
}

TEST_F(HexViews, AShortFileKeepsItsFirstRowAtTheTop) {
    show(many(40));
    view->scrollBy(500);
    EXPECT_EQ(view->topRow(), 0U);
    EXPECT_EQ(view->scrollPosition(), 0);
    EXPECT_GE(view->visiblePart(), 1);
}

TEST_F(HexViews, ANarrowViewHasShorterRowsAtTheSamePlace) {
    show(many(100'000));
    view->scrollToPart(0.5);
    const std::uint64_t first = view->topRow() * 16;
    view->setWidth((50 * character) + 20);
    EXPECT_EQ(view->bytesInRow(), 8);
    EXPECT_EQ(view->topRow() * 8, first);
}

TEST_F(HexViews, TheMouseSelectsInTheColumnWhereItBegan) {
    show("Hello bytes of\x01 a file, some more");
    mouse(QEvent::MouseButtonPress, view->pointOf(2, Column::Text));
    mouse(QEvent::MouseMove, view->pointOf(5, Column::Text));
    mouse(QEvent::MouseButtonRelease, view->pointOf(5, Column::Text));
    EXPECT_EQ(file->column(), Column::Text);
    EXPECT_TRUE(file->run(CommandId::Copy));
    EXPECT_EQ(copied(), u"llo ");
    mouse(QEvent::MouseButtonPress, view->pointOf(17, Column::Hex));
    mouse(QEvent::MouseMove, view->pointOf(16, Column::Hex));
    mouse(QEvent::MouseMove, view->pointOf(1, Column::Hex) - QPointF(300, 0)); // stays in hex
    mouse(QEvent::MouseButtonRelease, view->pointOf(16, Column::Hex));
    EXPECT_EQ(file->column(), Column::Hex);
    EXPECT_EQ(file->selected(), std::pair(std::uint64_t{0}, std::uint64_t{17}));
    file->show(0, 3);
    EXPECT_TRUE(file->run(CommandId::Copy));
    EXPECT_EQ(copied(), u"48 65 6C");
}

TEST_F(HexViews, BytesChangeOnlyAfterThatIsTurnedOn) {
    show(std::string("\x00\x01\x02\x03", 4));
    type(QStringLiteral("ff"));
    EXPECT_FALSE(document->modified());
    file->setEditing(true);
    type(QStringLiteral("f"));
    EXPECT_TRUE(file->lowDigit());
    EXPECT_EQ(file->caret(), 0U);
    type(QStringLiteral("eAbx")); // x is no digit
    EXPECT_EQ(file->bytes().read(0, 4), "\xFE\xAB\x02\x03");
    EXPECT_EQ(file->caret(), 2U);
    EXPECT_TRUE(document->modified());
    press(Qt::Key_Tab);
    type(QStringLiteral("Hi"));
    EXPECT_EQ(file->bytes().read(0, 4), "\xFE\xABHi");
    EXPECT_EQ(content(), std::string("\x00\x01\x02\x03", 4)); // not saved yet
    file->run(CommandId::Undo);
    EXPECT_EQ(file->bytes().read(0, 4), "\xFE\xAB\x02\x03");
    file->run(CommandId::Undo);
    EXPECT_FALSE(document->modified());
    file->run(CommandId::Redo);
    EXPECT_TRUE(document->modified());
}

TEST_F(HexViews, ASaveWritesTheBytesAndKeepsWhatIsTypedSince) {
    show(many(100));
    file->setEditing(true);
    type(QStringLiteral("aa"));
    bool saved = false;
    QObject::connect(document.get(), &Document::saved, [&] { saved = true; });
    document->save();
    type(QStringLiteral("bb"));
    ASSERT_TRUE(wait_for([&] { return saved; }));
    EXPECT_EQ(content()[0], '\xAA');
    EXPECT_EQ(content()[1], many(2)[1]);
    EXPECT_TRUE(document->modified());
    EXPECT_EQ(file->bytes().read(0, 2), "\xAA\xBB");
    saved = false;
    document->save();
    ASSERT_TRUE(wait_for([&] { return saved; }));
    EXPECT_EQ(content().substr(0, 2), "\xAA\xBB");
    EXPECT_EQ(content().size(), 100U);
    EXPECT_FALSE(document->modified());
}

TEST_F(HexViews, ASaveSeesThatAnotherProgramChangedTheFile) {
    show(many(100));
    file->setEditing(true);
    type(QStringLiteral("aa"));
    put("another text, not as long");
    std::optional<SaveError::Kind> error;
    QObject::connect(document.get(), &Document::saveFailed,
                     [&](const SaveError& failed) { error = failed.kind; });
    document->save();
    ASSERT_TRUE(wait_for([&] { return error.has_value(); }));
    EXPECT_EQ(*error, SaveError::Kind::ChangedOnDisk);
    EXPECT_EQ(content(), "another text, not as long");
}

TEST_F(HexViews, ChangesOfAnotherProgramShow) {
    show(many(100));
    put(many(200).substr(100));
    document->checkDisk();
    EXPECT_EQ(file->bytes().read(0, 100), many(200).substr(100));
    file->setEditing(true);
    type(QStringLiteral("aa"));
    put(many(50));
    document->checkDisk();
    EXPECT_EQ(file->bytes().size(), 100U); // changes are never lost without a question
    EXPECT_TRUE(document->modified());
}

TEST_F(HexViews, AQuitCannotKeepChangedBytesSoItAsks) {
    show(many(100));
    file->setEditing(true);
    type(QStringLiteral("aa"));
    std::optional<bool> kept;
    document->keepForNextLaunch([&](bool done) { kept = done; });
    EXPECT_EQ(kept, false);
}

TEST_F(HexViews, FindsTextAndBytes) {
    show(many(5000) + "Needle" + many(5000));
    HexFind& find = *file->find();
    find.openBar();
    find.setText(QStringLiteral("needle"));
    ASSERT_TRUE(wait_for([&] { return file->selected().first == 5000; }));
    EXPECT_EQ(file->selected().second, 5005U);
    find.setMatchCase(true);
    ASSERT_TRUE(wait_for([&] { return find.status() == u"Not found"; }));
    find.setBytes(true);
    EXPECT_TRUE(find.failed());
    find.setText(QStringLiteral("4e 65"));
    EXPECT_FALSE(find.failed());
    ASSERT_TRUE(wait_for([&] { return find.status().isEmpty(); }));
    EXPECT_EQ(file->selected(), std::pair(std::uint64_t{5000}, std::uint64_t{5001}));
}

TEST_F(HexViews, GoesToAnOffset) {
    show(many(5000));
    const auto back = file->placeKeeper();
    EXPECT_FALSE(file->goToLine(u"0x200").failed);
    EXPECT_EQ(file->caret(), 512U);
    EXPECT_TRUE(file->goToLine(u"5000").failed);
    EXPECT_TRUE(file->goToLine(u"abc").failed);
    back();
    EXPECT_EQ(file->caret(), 0U);
}

TEST_F(HexViews, AnEmptyFileShowsNothing) {
    show("");
    press(Qt::Key_Down);
    file->setEditing(true);
    type(QStringLiteral("a"));
    EXPECT_FALSE(document->modified());
    EXPECT_TRUE(file->goToLine(u"0").failed);
}
