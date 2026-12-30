// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "document.h"
#include "drawing_preview.h"
#include "preview.h"
#include "storage.h"
#include "table_preview.h"
#include "table_view.h"

#include <QClipboard>
#include <QDeadlineTimer>
#include <QGuiApplication>
#include <QImage>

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

class Previews : public testing::Test {
protected:
    void SetUp() override {
        folder = fs::path(testing::TempDir()) /
                 (std::string("ord_preview_") +
                  testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::remove_all(folder);
        fs::create_directories(folder);
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        storage = std::make_unique<Storage>(folder / "recovery");
        document = std::make_unique<Document>(storage.get());
    }
    void TearDown() override {
        document.reset();
        storage.reset();
        fs::remove_all(folder);
        QLocale::setDefault(QLocale::system());
    }
    void open(const std::string& name, std::string_view text) {
        std::ofstream(folder / name, std::ios::binary) << text;
        document->open(folder / name);
        ASSERT_TRUE(wait_for([&] { return document->loaded(); }));
    }
    void type(std::size_t offset, std::string_view what) {
        const Edit edit{.offset = offset, .inserted = what};
        document->edit({&edit, 1}, {});
    }

    fs::path folder;
    std::unique_ptr<Storage> storage;
    std::unique_ptr<Document> document;
};

constexpr std::string_view square =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="100" height="50"><rect width="50" height="50" fill="red"/></svg>)";

} // namespace

TEST_F(Previews, APlainTextHasNone) {
    open("a.txt", "one");
    EXPECT_TRUE(document->previewName().isEmpty());
    document->setPreviewMode(Document::PreviewOnly);
    EXPECT_EQ(document->previewMode(), Document::TextOnly);
    EXPECT_EQ(document->preview(), nullptr);
}

TEST_F(Previews, SvgIsAPictureThatFollowsTheText) {
    open("a.svg", square);
    EXPECT_EQ(document->previewName(), u"Preview");
    document->setPreviewMode(Document::Beside);
    auto* preview = qobject_cast<DrawingPreview*>(document->preview());
    ASSERT_NE(preview, nullptr);
    Picture& picture = *preview->picture();
    ASSERT_TRUE(wait_for([&] { return picture.isReady(); }));
    EXPECT_EQ(picture.size(), QSizeF(100, 50));
    EXPECT_EQ(picture.image().pixelColor(20, 20), QColor(Qt::red));
    EXPECT_EQ(picture.image().pixelColor(picture.image().width() - 5, 20).alpha(), 0);

    const std::size_t red = document->text().str().find("red");
    type(red, "dark");
    ASSERT_TRUE(wait_for([&] { return picture.image().pixelColor(20, 20) == QColor("darkred"); }));
    type(0, "<"); // the last picture stays while the text is broken
    ASSERT_TRUE(wait_for([&] { return !preview->error().isEmpty(); }));
    EXPECT_TRUE(picture.isReady());
}

TEST_F(Previews, SvgGetsSharperWhenItIsLarge) {
    open("a.svg", square);
    document->setPreviewMode(Document::PreviewOnly);
    Picture& picture = *qobject_cast<DrawingPreview*>(document->preview())->picture();
    ASSERT_TRUE(wait_for([&] { return picture.isReady(); }));
    picture.want(QRectF(40, 10, 20, 10), 20);
    ASSERT_TRUE(wait_for([&] { return !picture.detail().image.isNull(); }));
    EXPECT_EQ(picture.detail().image.size(), QSize(400, 200));
    EXPECT_EQ(picture.detail().image.pixelColor(195, 50), QColor(Qt::red));
    EXPECT_EQ(picture.detail().image.pixelColor(205, 50).alpha(), 0);
}

TEST_F(Previews, SvgLoadsNoOtherFile) {
    QImage secret(50, 50, QImage::Format_RGB32);
    secret.fill(Qt::blue);
    const QString file = QString::fromStdString((folder / "secret.png").string());
    ASSERT_TRUE(secret.save(file));
    for (const QString& link :
         {file, QStringLiteral("file://") + file, QStringLiteral("secret.png")}) {
        const Drawing::Result result = Drawing::draw(
            QStringLiteral(
                R"(<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="50" height="50"><image width="50" height="50" xlink:href="%1" href="%1"/></svg>)")
                .arg(link)
                .toUtf8());
        ASSERT_FALSE(result.image.isNull());
        EXPECT_EQ(result.image.pixelColor(20, 20).alpha(), 0) << link.toStdString();
    }
}

TEST_F(Previews, NoEntityHidesALinkInSvg) {
    const QByteArray svg = Drawing::withoutLinks(
        R"(<!DOCTYPE svg [<!ENTITY a "/etc/hosts"><!ENTITY b '<image &#104;ref="/etc/hosts"/>'>]>
<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink"><image xlink:href="&a;"/>&b;<use href="#x"/><script>a</script></svg>)");
    EXPECT_FALSE(svg.contains("hosts"));
    EXPECT_FALSE(svg.contains("script"));
    EXPECT_TRUE(svg.contains("href=\"#x\"")) << svg.toStdString();
}

TEST_F(Previews, AnotherLanguageEndsThePreview) {
    open("a.svg", square);
    document->setPreviewMode(Document::PreviewOnly);
    document->setLanguage(plain_text(), true);
    EXPECT_EQ(document->previewMode(), Document::TextOnly);
    EXPECT_TRUE(document->previewName().isEmpty());
}

class Tables : public Previews {
protected:
    TablePreview& show(std::string_view text) {
        open("a.csv", text);
        document->setPreviewMode(Document::PreviewOnly);
        auto* table = qobject_cast<TablePreview*>(document->preview());
        EXPECT_TRUE(wait_for([&] { return table->isReady(); }));
        return *table;
    }
    // After the next result
    static std::string column(TablePreview& table, std::size_t column) {
        std::string all;
        for (const std::uint32_t row : table.rows()) {
            all += table.table()->cell(row, column) + " ";
        }
        return all;
    }
};

TEST_F(Tables, TheNameIsTable) {
    TablePreview& table = show("a,b\n1,2\n");
    EXPECT_EQ(document->previewName(), u"Table");
    EXPECT_EQ(table.rowsText(), u"1 row");
    EXPECT_EQ(table.separatorName(), u"Comma");
    EXPECT_EQ(table.nameOf(1), u"b");
}

TEST_F(Tables, AHeaderSortsInThreeSteps) {
    TablePreview& table = show("a\n2\n3\n1\n");
    table.sortNext(0);
    EXPECT_EQ(table.orderOf(0), 1);
    EXPECT_TRUE(wait_for([&] { return column(table, 0) == "1 2 3 "; }));
    table.sortNext(0);
    EXPECT_TRUE(wait_for([&] { return column(table, 0) == "3 2 1 "; }));
    table.sortNext(0);
    EXPECT_EQ(table.orderOf(0), 0);
    EXPECT_TRUE(wait_for([&] { return column(table, 0) == "2 3 1 "; }));
}

TEST_F(Tables, FollowsTheTextAndKeepsTheFilters) {
    TablePreview& table = show("a,b\nx,1\ny,2\nX,3\n");
    table.setFilter(0, {.condition = CsvFilter::Condition::Is, .text = "x"});
    EXPECT_TRUE(wait_for([&] { return table.rowsText() == u"2 of 3 rows"; }));
    type(document->text().size(), "x,4\n");
    EXPECT_TRUE(wait_for([&] { return column(table, 1) == "1 3 4 "; }));
    table.clearFilters();
    EXPECT_TRUE(wait_for([&] { return table.rowsText() == u"4 rows"; }));
}

TEST_F(Tables, ThePanelFiltersByConditionAndValue) {
    TablePreview& table = show("a,b\n1,Åre\n2,are\n3,Oslo\n4,\n");
    table.openFilter(1);
    TableFilter& filter = *table.filter();
    ASSERT_TRUE(wait_for([&] { return filter.rowCount() == 4; }));
    const auto value = [&](int row) {
        return filter.data(filter.index(row), TableFilter::ValueRole).toString();
    };
    EXPECT_EQ(value(2), u"Oslo");
    EXPECT_EQ(value(3), u"(empty)");
    filter.toggle(2);
    EXPECT_TRUE(wait_for([&] { return column(table, 0) == "1 2 4 "; }));
    filter.clear();
    filter.setCondition(1); // contains
    filter.setText(QStringLiteral("ARE"));
    EXPECT_TRUE(wait_for([&] { return column(table, 0) == "1 2 "; }));
    filter.setSearch(QStringLiteral("os"));
    EXPECT_EQ(filter.rowCount(), 1);
    filter.setSearch({});
    filter.clear();
    filter.setAll(false);
    EXPECT_TRUE(wait_for([&] { return table.noneFound(); }));
}

TEST_F(Tables, CopiesTheRowsThatShow) {
    TablePreview& table = show("a,b\n1,x\n2,\"one\ntwo\"\n3,z\n");
    EXPECT_TRUE(table.run(CommandId::SelectAll));
    table.setFilter(0, {.hidden = {"3"}});
    ASSERT_TRUE(wait_for([&] { return table.selectedCount() == 2; }));
    EXPECT_TRUE(table.run(CommandId::Copy));
    EXPECT_EQ(QGuiApplication::clipboard()->text(), u"1\tx\n2\t\"one\ntwo\"");
}

TEST_F(Tables, AnotherSeparatorOrHeaderForgetsTheFilters) {
    TablePreview& table = show("a;b\n1;2\n");
    table.setFilter(0, {.hidden = {"1"}});
    table.choose(QStringLiteral("preview-separator"), 4);
    ASSERT_TRUE(wait_for([&] { return table.rows().size() == 2; }));
    EXPECT_FALSE(table.isFiltered());
    EXPECT_EQ(table.nameOf(0), u"Column 1");
    table.choose(QStringLiteral("preview-separator"), 0);
    EXPECT_TRUE(wait_for([&] { return table.table()->columns() == 1; }));
}

TEST_F(Tables, AnOpenQuoteHasANotice) {
    EXPECT_EQ(show("a,b\n1,\"x\n").notice(),
              u"The quote in line 2 never closes, so it shows as plain text.");
}
