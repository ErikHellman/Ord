// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "document.h"
#include "editor_view.h"
#include "highlighter.h"

#include <gtest/gtest.h>

#include <QElapsedTimer>
#include <QEventLoop>
#include <QQuickWindow>

#include <random>

namespace ord {
namespace {

class Colors : public testing::Test {
protected:
    void SetUp() override { Grammar::set_folder(ORD_GRAMMAR_FOLDER); }

    static void finish(Highlighter& highlighter) {
        QElapsedTimer time;
        time.start();
        while (!highlighter.idle() && time.elapsed() < 5'000) {
            QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 20);
        }
        ASSERT_TRUE(highlighter.idle());
    }
    static SyntaxSpans right(const Text& text) {
        return SyntaxTree::parse(Grammar::named("cpp"), text)->spans(0, text.size());
    }

    Highlighter highlighter;
    const Language& cpp = *language_by_id("cpp");
};

TEST_F(Colors, ComeForTheVisiblePart) {
    const Text text("int main() { return 0; }");
    highlighter.setText(text, cpp);
    EXPECT_TRUE(highlighter.idle()); // nobody looks
    highlighter.show(this, 0, text.size());
    finish(highlighter);
    EXPECT_EQ(highlighter.spans(this, 0, text.size()), right(text));
    ASSERT_EQ(highlighter.spans(this, 14, 16).size(), 1U);
    EXPECT_EQ(highlighter.spans(this, 14, 16)[0],
              (SyntaxSpan{.begin = 14, .end = 16, .kind = SyntaxKind::Keyword}));
    highlighter.setText(text, plain_text());
    EXPECT_TRUE(highlighter.idle());
    EXPECT_TRUE(highlighter.spans(this, 0, text.size()).empty());
}

TEST_F(Colors, FollowFastTyping) {
    TextBuffer buffer(Text("int a;\n// b\nint c;\n"));
    highlighter.setText(buffer.text(), cpp);
    highlighter.show(this, 0, buffer.text().size());
    std::mt19937 random(3);
    for (int i = 0; i < 200; ++i) {
        const Edit edit{.offset = random() % (buffer.text().size() + 1), .inserted = "\"x "};
        const Change change = buffer.edit({&edit, 1});
        highlighter.edited(buffer.text(), change);
        if (i % 7 == 0) {
            QCoreApplication::processEvents();
        }
    }
    finish(highlighter);
    const std::size_t size = buffer.text().size();
    const auto fresh = SyntaxTree::parse(Grammar::named("cpp"), buffer.text());
    ASSERT_TRUE(fresh);
    ASSERT_FALSE(highlighter.spans(this, 0, size).empty());
    EXPECT_LE(highlighter.spans(this, 0, size).back().end, size);
}

TEST_F(Colors, ComeAfterAFarScroll) {
    std::string content;
    for (int i = 0; i < 20'000; ++i) {
        content += "return 1;\n";
    }
    const Text text(content);
    highlighter.setText(text, cpp);
    highlighter.show(this, 0, 500);
    finish(highlighter);
    EXPECT_TRUE(highlighter.spans(this, 150'000, 150'010).empty());
    highlighter.show(this, 150'000, 150'500);
    finish(highlighter);
    EXPECT_FALSE(highlighter.spans(this, 150'000, 150'010).empty());
}

TEST_F(Colors, EndWhileTheThreadWorks) {
    std::string content;
    for (int i = 0; i < 100'000; ++i) {
        content += "int f(int a) { return a; }\n";
    }
    auto document = std::make_unique<Document>();
    document->create(Text(content));
    document->setLanguage(cpp);
    document->highlighter().show(this, 0, 1000);
    EXPECT_FALSE(document->highlighter().idle());
    document.reset(); // stops the parse
}

TEST_F(Colors, FadeInTheView) {
    QQuickWindow window;
    window.resize(400, 200);
    auto* view = new EditorView(window.contentItem());
    view->start();
    view->setSize(QSizeF(400, 200));
    view->setProperty("textColor", QColor(Qt::black));
    view->setProperty("syntaxColors", QVariant::fromValue(QList<QColor>(12, QColor(Qt::red))));
    Document document;
    document.create(Text("return\n"));
    document.setLanguage(cpp);
    view->setDocument(&document);
    window.show();
    const auto has_red = [&window] {
        const QImage image = window.grabWindow();
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QColor color = image.pixelColor(x, y);
                if (color.red() > 200 && color.green() < 60) {
                    return true;
                }
            }
        }
        return false;
    };
    QElapsedTimer time;
    time.start();
    while (!has_red() && time.elapsed() < 5'000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    EXPECT_TRUE(has_red());
}

} // namespace
} // namespace ord
