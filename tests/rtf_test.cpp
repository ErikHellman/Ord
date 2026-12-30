// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/encoding.h"
#include "core/rtf.h"
#include "page_text.h"

#include <gtest/gtest.h>

using namespace ord;

namespace {

Page read(std::string_view inside) {
    return read_rtf("{\\rtf1\\ansi\\ansicpg1252\\deff0{\\fonttbl{\\f0\\fswiss Arial;}{\\f1\\fnil"
                    "\\fcharset204 Times;}{\\f2\\ftech\\fcharset2 Symbol;}}"
                    "{\\colortbl;\\red255\\green0\\blue16;\\red0\\green0\\blue0;}"
                    "{\\*\\generator None;}{\\info{\\title secret}}" +
                    std::string(inside) + "}");
}

const PageStyle& style_at(const Page& page, std::string_view text) {
    static const PageStyle none;
    for (const PageBlock& block : page.blocks) {
        const std::size_t at = block.text.text.find(text);
        for (const PageText::Run& run : block.text.runs) {
            if (at != std::string::npos && run.begin <= at && at < run.end) {
                return run.style;
            }
        }
    }
    ADD_FAILURE() << text;
    return none;
}

} // namespace

TEST(RtfTexts, Styles) {
    const Page page = read("\\pard\\qc\\fs48\\b Big\\b0\\fs24\\par\\pard plain {\\i\\cf1 red} "
                           "\\ul under\\ulnone {\\super 2}\\line next\\par");
    EXPECT_EQ(text_of(page), "Big\nplain red under2\nnext\n");
    EXPECT_EQ(page.blocks[0].align, PageAlign::Center);
    EXPECT_EQ(page.blocks[1].align, PageAlign::Left);
    EXPECT_TRUE(style_at(page, "Big").bold);
    EXPECT_FLOAT_EQ(style_at(page, "Big").scale, 2);
    EXPECT_EQ(style_at(page, "red").color, 0xFF0010);
    EXPECT_TRUE(style_at(page, "red").italic);
    EXPECT_FALSE(style_at(page, "under").italic);
    EXPECT_TRUE(style_at(page, "under").underline);
    EXPECT_EQ(style_at(page, "2").script, PageStyle::Script::Above);
    ASSERT_EQ(page.families.size(), 1U);
    EXPECT_EQ(page.families[0], "Arial");
}

TEST(RtfTexts, Characters) {
    EXPECT_EQ(
        text_of(read("\\'e4\\u8364?\\uc2\\u228\\'c3\\'a4x\\uc1 {\\f1 \\'e4}\\u-10179?\\u-8704?"
                     "\\~\\emdash\\{\\\\ {\\f2\\'b7}\\par")),
        "ä€äxд😀\u00A0—{\\ •\n");
}

TEST(RtfTexts, Tables) {
    const Page page = read(
        "before\\par\\trowd\\clbrdrt\\brdrs\\cellx1000\\clcbpat1\\cellx2000\\intbl a\\cell "
        "b\\par c\\cell\\row\\trowd\\clmgf\\cellx1000\\clmrg\\cellx2000\\intbl wide\\cell\\cell"
        "\\row\\pard after\\par");
    EXPECT_EQ(text_of(page), "before\na|b\nc|\nwide|\nafter\n");
    EXPECT_TRUE(page.blocks[1].lines);
    EXPECT_EQ(page.blocks[1].rows[0][1].background, 0xFF0010);
    EXPECT_EQ(page.blocks[1].rows[1][0].span, 2);
}

TEST(RtfTexts, PicturesAndLinks) {
    const Page page =
        read("{\\field{\\*\\fldinst{HYPERLINK \"https://a.example\"}}{\\fldrslt here}} there"
             "{\\*\\shppict{\\pict\\pngblip\\picwgoal1500\\pichgoal300 89504e\n47}}"
             "{\\nonshppict{\\pict\\wmetafile8 0102}}\\par");
    EXPECT_EQ(text_of(page), "here there\uFFFC\n");
    ASSERT_EQ(page.links.size(), 1U);
    EXPECT_EQ(page.links[0].target, "https://a.example");
    EXPECT_EQ(style_at(page, "here").link, 0);
    EXPECT_EQ(style_at(page, "there").link, -1);
    ASSERT_EQ(page.images.size(), 1U);
    EXPECT_EQ(page.images[0].source, "data:image/png;base64,iVBORw==");
    EXPECT_FLOAT_EQ(page.images[0].width, 100);
}

TEST(RtfTexts, BrokenOnes) {
    read_rtf("");
    read_rtf("{\\");
    read_rtf("\\'");
    read_rtf("}}}\\bin99999999 x");
    read_rtf("{\\pict\\pngblip abc");
    read_rtf(std::string(100'000, '{') + "x" + std::string(100'000, '}'));
    read_rtf("\\intbl\\cell\\cell\\row\\u-1");
}

TEST(RtfTexts, AZeroByteAtTheEndIsNoBinaryFile) {
    const auto decoded = [](std::string bytes) {
        const auto data = std::make_shared<std::string>(std::move(bytes));
        return decode_text({data, data->data()}, data->size());
    };
    const std::string text = std::string("{\\rtf1 x}\n") + '\0';
    const DecodedText rtf = decoded(text);
    EXPECT_FALSE(rtf.binary);
    std::string stored;
    ASSERT_TRUE(encode_text(rtf.text, rtf.format, [&](std::string_view part) {
        stored += part;
        return true;
    }));
    EXPECT_EQ(stored, text);
    EXPECT_TRUE(decoded(std::string("{\\rtf1 ") + '\0' + "x}").binary);
    EXPECT_TRUE(decoded(std::string("some text") + '\0').binary);
}
