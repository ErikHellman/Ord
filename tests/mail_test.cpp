// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/charset.h"
#include "core/mail.h"
#include "page_text.h"

#include <gtest/gtest.h>

using namespace ord;

namespace {

Mail read(const std::string& text) {
    return read_mail(text, test_words("Europe/Stockholm"));
}

} // namespace

TEST(Mails, ShowsHeadAndText) {
    const Mail mail =
        read("From: =?utf-8?Q?K=C3=A4te?= <k@a.example>\r\nTo: b@a.example,\r\n"
             " c@a.example\r\nSubject: =?iso-8859-1?B?SGVq?=\r\n =?iso-8859-1?Q?_d=E5?=\r\n"
             "Date: Mon, 5 Jan 2026 10:00:00 -0500 (EST)\r\n\r\n"
             "Hello\r\nyou\r\n\r\n> old\r\n>> older\r\n");
    EXPECT_EQ(text_of(mail.page), "Hej då\nFrom|Käte <k@a.example>|\nTo|b@a.example, c@a.example|\n"
                                  "Date|2026-01-05, 16:00|\nHello\nyou\nold\nolder\n");
    EXPECT_EQ(mail.page.containers.size(), 2U);
}

TEST(Mails, PrefersHtmlAndListsAttachments) {
    const std::string text =
        "Subject: s\nContent-Type: multipart/mixed; boundary=\"a b\"\n\nignored\n--a b\n"
        "Content-Type: multipart/related; boundary=r\n\n--r\n"
        "Content-Type: multipart/alternative; boundary=c\n\n--c\n\nplain\n--c\n"
        "Content-Type: text/html; charset=windows-1252\nContent-Transfer-Encoding: "
        "quoted-printable\n\n"
        "<p style=3D\"color:red\">H=E4llo =\nyou</p><script>bad()</script><img "
        "src=3D\"cid:p1\">\n--c--\n"
        "--r\nContent-Type: image/png; name=p.png\nContent-ID: <p1>\nContent-Transfer-Encoding: "
        "base64\n\n"
        "iVBO\nRw==\n--r--\n--a b\nContent-Type: application/pdf\n"
        "Content-Disposition: attachment;\n filename*0*=utf-8''r%C3%A4;\n filename*1=\"k.pdf\"\n"
        "Content-Transfer-Encoding: base64\n\nAAAA\n--a b--\n";
    const Mail mail = read(text);
    const std::string shown = text_of(mail.page);
    EXPECT_TRUE(shown.contains("Hällo you")) << shown;
    EXPECT_FALSE(shown.contains("plain"));
    EXPECT_FALSE(shown.contains("bad"));
    EXPECT_TRUE(shown.contains("1 attachment\nräk.pdf (3 bytes)")) << shown;
    EXPECT_FALSE(shown.contains("p.png"));
    ASSERT_TRUE(mail.pictures.contains("p1"));
    EXPECT_EQ(mail.pictures.at("p1"), "\x89PNG");
    EXPECT_TRUE(std::ranges::any_of(mail.page.blocks, &PageBlock::card));
}

TEST(Mails, FlowedText) {
    EXPECT_TRUE(text_of(read("Content-Type: text/plain; format=flowed\n\none \ntwo\nthree\n").page)
                    .ends_with("one two\nthree\n"));
}

TEST(Mails, SeveralInOneFile) {
    const std::string shown =
        text_of(read("From a@a Mon\nSubject: one\n\nx\n\nFrom b@b Tue\nSubject: two\n\ny\n").page);
    EXPECT_TRUE(shown.contains("one") && shown.contains("two") && shown.contains("y")) << shown;
}

TEST(Mails, BrokenOnes) {
    for (const char* text : {"", "\n", "x", "From ", "Content-Type: multipart/mixed; boundary=\"",
                             "Content-Type: multipart/mixed; boundary=x\n\n--x",
                             "Content-Type: multipart/mixed; boundary=x\n\n--x\n--x\n",
                             "Subject: =?utf-8?B?", "Subject: =?=?=?Q?=", "Date: 1 Jan"}) {
        EXPECT_FALSE(read(text).page.blocks.empty()) << text;
    }
}

TEST(Charsets, Names) {
    EXPECT_EQ(to_utf8("\xE4", "ISO-8859-1"), "ä");
    EXPECT_EQ(to_utf8("\x80", "unknown//x"), "€");
    EXPECT_EQ(to_utf8("\x82\xA0", "cp932"), "あ");
    EXPECT_EQ(to_utf8("a\xFF", "utf-8"), "a\xEF\xBF\xBD");
    EXPECT_EQ(from_base64("TWE=TQ=="), "MaM");
    EXPECT_EQ(to_base64("Ma"), "TWE=");
    EXPECT_FALSE(is_utf8("\xED\xA0\x80"));
}
