// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/html.h"
#include "core/markdown.h"
#include "core/page.h"

#include <gtest/gtest.h>

#include <algorithm>

using namespace ord;
using Kind = PageBlock::Kind;

namespace {

// The styles as short marks, such as "one **two**"
std::string marked(const PageText& text) {
    std::string all;
    for (const PageText::Run& run : text.runs) {
        std::string mark;
        const PageStyle& style = run.style;
        mark += style.bold ? "*" : "";
        mark += style.italic ? "/" : "";
        mark += style.strike ? "~" : "";
        mark += style.code ? "`" : "";
        mark += style.key ? "#" : "";
        mark += style.link >= 0 ? "@" : "";
        const std::string part =
            style.image >= 0 ? "image" : text.text.substr(run.begin, run.end - run.begin);
        all += mark.empty() && style.image < 0 ? part : "{" + mark + part + "}";
    }
    return all;
}

Page html(std::string_view text, bool styled = true) {
    PageBuilder builder(styled);
    read_html(text, builder);
    return builder.finish();
}

} // namespace

TEST(Markdown, BlocksKeepTheirLines) {
    Grammar::set_folder(ORD_GRAMMAR_FOLDER);
    const Page page = read_markdown("# One *two*\n\ntext and\nmore\n\n---\n\n```cpp\nint a;\n\n"
                                    "int b;\n```\n");
    ASSERT_EQ(page.blocks.size(), 4U);
    EXPECT_EQ(page.blocks[0].kind, Kind::Heading);
    EXPECT_EQ(page.blocks[0].level, 1);
    EXPECT_EQ(marked(page.blocks[0].text), "One {/two}");
    EXPECT_EQ(page.blocks[1].text.text, "text and more");
    EXPECT_EQ(page.blocks[1].line, 2U);
    EXPECT_EQ(page.blocks[2].kind, Kind::Rule);
    EXPECT_EQ(page.blocks[3].kind, Kind::Code);
    EXPECT_EQ(page.blocks[3].language, "cpp");
    EXPECT_EQ(page.blocks[3].text.text, "int a;\n\nint b;");
    EXPECT_EQ(page.blocks[3].line, 8U);
    EXPECT_GT(page.blocks[3].text.runs.size(), 2U); // has colors
}

TEST(Markdown, Styles) {
    const Page page =
        read_markdown("**bold** ~~old~~ `a  b` <kbd>Ctrl</kbd> [link](http://a.b \"t\") "
                      "x&amp;y&nbsp;z  \nnext https://ord.example");
    ASSERT_EQ(page.blocks.size(), 1U);
    EXPECT_EQ(marked(page.blocks[0].text),
              "{*bold} {~old} {`a  b} {#Ctrl} {@link} x&y\u00A0z\nnext {@https://ord.example}");
    ASSERT_EQ(page.links.size(), 2U);
    EXPECT_EQ(page.links[0].target, "http://a.b");
    EXPECT_EQ(page.links[0].title, "t");
}

TEST(Markdown, ListsAndTasks) {
    const Page page =
        read_markdown("- one\n  - two\n\n    more\n- [x] done\n- [ ] open\n\n3. three\n4.\n");
    ASSERT_EQ(page.blocks.size(), 7U);
    const auto item = [&](std::size_t block) {
        return page.containers[static_cast<std::size_t>(page.blocks[block].container)];
    };
    EXPECT_EQ(item(0).marker, "•");
    EXPECT_EQ(item(1).marker, "◦");
    EXPECT_EQ(page.blocks[1].container, page.blocks[2].container);
    EXPECT_EQ(item(1).parent, page.blocks[0].container);
    EXPECT_EQ(item(3).task, PageContainer::Task::Done);
    EXPECT_EQ(item(4).task, PageContainer::Task::Open);
    EXPECT_EQ(item(5).marker, "3.");
    EXPECT_EQ(item(6).marker, "4.");
    EXPECT_TRUE(page.blocks[6].text.empty());
}

TEST(Markdown, QuotesAndAlerts) {
    const Page page = read_markdown("> [!WARNING]\n> Do not.\n\ntext\n\n> [!note]\n>\n> - a\n\n"
                                    "> [!NOTE] is no alert\n\n> plain\n");
    using C = PageContainer::Kind;
    ASSERT_EQ(page.containers.size(), 5U);
    EXPECT_EQ(page.containers[0].kind, C::Alert);
    EXPECT_EQ(page.containers[0].alert, PageContainer::Alert::Warning);
    EXPECT_EQ(page.blocks[0].text.text, "Do not.");
    EXPECT_EQ(page.containers[1].kind, C::Alert);
    EXPECT_EQ(page.blocks[2].text.text, "a");
    EXPECT_EQ(page.containers[3].kind, C::Quote);
    EXPECT_EQ(page.containers[4].kind, C::Quote);
}

TEST(Markdown, Tables) {
    const Page page = read_markdown("| a | b |\n|:-:|--:|\n| 1 | **2** |\n| 3 |\n");
    ASSERT_EQ(page.blocks.size(), 1U);
    const auto& rows = page.blocks[0].rows;
    ASSERT_EQ(rows.size(), 3U);
    EXPECT_TRUE(rows[0][0].header);
    EXPECT_EQ(rows[1][0].align, PageAlign::Center);
    EXPECT_EQ(rows[1][1].align, PageAlign::Right);
    EXPECT_EQ(marked(rows[1][1].text), "{*2}");
    EXPECT_EQ(rows[2].size(), 2U);
}

TEST(Markdown, FrontMatterIsATable) {
    const Page yaml = read_markdown("---\ntitle: \"One\"\ntags:\n  - a\n  - b\n---\n# Two\n");
    ASSERT_EQ(yaml.blocks.size(), 2U);
    ASSERT_EQ(yaml.blocks[0].rows.size(), 2U);
    EXPECT_EQ(yaml.blocks[0].rows[0][1].text.text, "One");
    EXPECT_EQ(yaml.blocks[0].rows[1][1].text.text, "a, b");
    EXPECT_EQ(yaml.blocks[1].line, 6U);
    const Page toml = read_markdown("+++\na = 1\n[b]\nc = 'x'\n+++\ntext\n");
    ASSERT_EQ(toml.blocks.size(), 2U);
    EXPECT_EQ(toml.blocks[0].rows[1][0].text.text, "b.c");
    EXPECT_EQ(read_markdown("---\n\ntext\n").blocks.front().kind, Kind::Rule);
}

TEST(Markdown, HtmlAroundText) {
    const Page page = read_markdown("<div align=\"center\">\n\n# Title\n\n<img src=\"a.png\" "
                                    "width=\"50%\"> <b>x</b>\n\n</div>\n\nafter "
                                    "<script>alert(1)</script>\n\n<!-- no\n\nno -->\n");
    ASSERT_EQ(page.blocks.size(), 3U);
    EXPECT_EQ(page.blocks[0].align, PageAlign::Center);
    EXPECT_EQ(marked(page.blocks[1].text), "{image} {*x}");
    EXPECT_EQ(page.blocks[1].align, PageAlign::Center);
    EXPECT_FLOAT_EQ(page.images[0].width, -0.5F);
    EXPECT_EQ(page.blocks[2].text.text, "after");
    EXPECT_EQ(page.blocks[2].align, PageAlign::Left);
}

TEST(Markdown, ImagesHaveTheirText) {
    const Page page = read_markdown("![a *b*](c%20d.png \"t\")\n");
    ASSERT_EQ(page.images.size(), 1U);
    EXPECT_EQ(page.images[0].source, "c%20d.png");
    EXPECT_EQ(page.images[0].alt, "a b");
}

TEST(Markdown, HeadingsHaveAnchors) {
    const Page page = read_markdown("# What's new?\n# A-b_c d\n# A-b_c d\n");
    EXPECT_EQ(page.blocks[0].anchor, "whats-new");
    EXPECT_EQ(page.blocks[1].anchor, "a-b_c-d");
    EXPECT_EQ(page.blocks[2].anchor, "a-b_c-d-1");
}

TEST(Html, SpacesAndEntities) {
    const Page page = html("<p> one\n  <b> two </b>  three &lt;&#65;&#x42;&euro;&#128;&unknown; "
                           "</p>tail<pre>\n a\n  b\n</pre>");
    ASSERT_EQ(page.blocks.size(), 3U);
    EXPECT_EQ(marked(page.blocks[0].text), "one {*two }three <AB€€&unknown;");
    EXPECT_EQ(page.blocks[1].text.text, "tail");
    EXPECT_EQ(page.blocks[2].text.text, " a\n  b");
}

TEST(Html, StylesOfAMail) {
    const Page page = html("<style>p { color: red }</style><title>x</title><p style='color:#f00; "
                           "font-size: 32px;text-align:center'>a<span "
                           "style='display:none'>b</span></p>");
    ASSERT_EQ(page.blocks.size(), 1U);
    EXPECT_EQ(page.blocks[0].text.text, "a");
    EXPECT_EQ(page.blocks[0].text.runs[0].style.color, 0xFF0000);
    EXPECT_FLOAT_EQ(page.blocks[0].text.runs[0].style.scale, 2);
    EXPECT_EQ(page.blocks[0].align, PageAlign::Center);
}

TEST(Html, LayoutTablesAreNoTables) {
    const Page page =
        html("<table><tr><td><table><tr><td><h1>Hello</h1></td></tr></table></td></tr>"
             "<tr><td>text</td></tr></table>");
    ASSERT_EQ(page.blocks.size(), 2U);
    EXPECT_EQ(page.blocks[0].kind, Kind::Heading);
    EXPECT_EQ(page.blocks[1].text.text, "text");
    const Page data = html("<table border=1><tr><td>a<td>b<p>c<tr><td colspan=2>d</table>e");
    ASSERT_EQ(data.blocks.size(), 2U);
    ASSERT_EQ(data.blocks[0].rows.size(), 2U);
    EXPECT_EQ(data.blocks[0].rows[0][1].text.text, "b\nc");
    EXPECT_EQ(data.blocks[0].rows[1][0].span, 2);
    EXPECT_TRUE(data.blocks[0].lines);
}

TEST(Html, WrongTagsDoNoHarm) {
    const Page row = html("<table border=1><td>a<td>b<tr><td>d</table>");
    ASSERT_FALSE(row.blocks.empty());
    EXPECT_EQ(row.blocks[0].rows.size(), 2U);
    const Page page = html("</b></table><li>a<li>b</ul><i>c</p>d<td>e</td><img><a href=x");
    std::string all;
    for (const PageBlock& block : page.blocks) {
        all += block.text.text;
    }
    EXPECT_EQ(all, "abcde");
    std::string deep;
    for (int i = 0; i < 5000; ++i) {
        deep += "<blockquote>";
    }
    EXPECT_EQ(html(deep + "x").blocks.size(), 1U);
}
