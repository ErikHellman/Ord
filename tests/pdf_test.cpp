// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/encoding.h"
#include "core/file_kind.h"
#include "core/pdf.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>

using namespace ord;

namespace {

class Pdfs : public testing::Test {
protected:
    void SetUp() override {
        if (!std::filesystem::exists(ORD_PDFIUM)) {
            GTEST_SKIP() << "without PDFium";
        }
        Pdf::set_library(ORD_PDFIUM);
    }
    static auto open(const char* name, const std::string& password = {}) {
        return Pdf::open(std::filesystem::path(ORD_SAMPLES) / "pdf" / name, password);
    }
};

std::array<int, 3> color(const Pdf::Image& image, int x, int y) {
    const auto at = static_cast<std::size_t>(((y * image.width) + x) * 4);
    return {image.pixels[at + 2], image.pixels[at + 1], image.pixels[at]};
}

constexpr std::array white{255, 255, 255};
constexpr std::array red{255, 0, 0};
constexpr std::array blue{0, 0, 255};

} // namespace

TEST_F(Pdfs, PagesHaveSizes) {
    const auto pdf = open("sample.pdf");
    ASSERT_TRUE(pdf);
    ASSERT_EQ((*pdf)->pages().size(), 3U);
    EXPECT_EQ((*pdf)->pages()[0].height, 300);
    EXPECT_EQ((*pdf)->pages()[1].width, 300); // turned
    EXPECT_EQ((*pdf)->pages()[2].width, 400);
    EXPECT_TRUE((*pdf)->may_copy());
}

TEST_F(Pdfs, RendersPartsAtEachScale) {
    const auto pdf = open("sample.pdf");
    ASSERT_TRUE(pdf);
    const Pdf::Image all = (*pdf)->render(0, 1, 0, 0, 200, 300);
    ASSERT_EQ(all.pixels.size(), 200U * 300 * 4);
    EXPECT_EQ(color(all, 40, 35), red);
    EXPECT_EQ(color(all, 5, 5), white);
    EXPECT_EQ(color(all, 60, 270), blue); // a field of a form
    const Pdf::Image part = (*pdf)->render(0, 4, 100, 100, 50, 50);
    EXPECT_EQ(color(part, 10, 10), red);
    std::stop_source stop;
    stop.request_stop();
    EXPECT_TRUE((*pdf)->render(0, 1, 0, 0, 200, 300, stop.get_token()).pixels.empty());
}

TEST_F(Pdfs, TextHasPlaces) {
    const auto pdf = open("sample.pdf");
    ASSERT_TRUE(pdf);
    const auto text = (*pdf)->text(0);
    EXPECT_TRUE(text->text.starts_with("Hello World")) << text->text;
    ASSERT_EQ(text->begins.size(), text->areas.size());
    const Pdf::Rect first = text->areas[0];
    EXPECT_NEAR(first.left, 20, 2);
    EXPECT_GT(first.bottom, 95); // 200 from the bottom of 300
    EXPECT_LT(first.top, 95);
    const auto turned = (*pdf)->text(1);
    ASSERT_TRUE(turned->text.starts_with("Turned"));
    EXPECT_LT(turned->areas[0].top, turned->areas[3].top); // from the top to the bottom
}

TEST_F(Pdfs, LinksButNoScripts) {
    const auto pdf = open("sample.pdf");
    ASSERT_TRUE(pdf);
    const auto text = (*pdf)->text(0);
    ASSERT_EQ(text->links.size(), 4U);
    EXPECT_EQ(text->links[0].page, 2);
    EXPECT_EQ(text->links[0].top, 100);
    EXPECT_TRUE(text->links[0].area.contains(30, 190));
    EXPECT_EQ(text->links[1].target, "https://example.com/");
    EXPECT_EQ(text->links[2].target, "other.txt");
    EXPECT_EQ(text->links[3].target, "https://example.org/a");
}

TEST_F(Pdfs, PasswordsAndPermissions) {
    EXPECT_EQ(open("locked.pdf").error(), Pdf::Error::NeedsPassword);
    EXPECT_EQ(open("locked.pdf", "wrong").error(), Pdf::Error::NeedsPassword);
    const auto pdf = open("locked.pdf", "sesame");
    ASSERT_TRUE(pdf);
    EXPECT_TRUE((*pdf)->text(0)->text.starts_with("A secret"));
    const auto closed = open("no-copy.pdf");
    ASSERT_TRUE(closed);
    EXPECT_FALSE((*closed)->may_copy());
}

TEST_F(Pdfs, DamagedFilesDoNoHarm) {
    std::ifstream in(std::filesystem::path(ORD_SAMPLES) / "pdf" / "sample.pdf", std::ios::binary);
    const std::string whole{std::istreambuf_iterator<char>(in), {}};
    EXPECT_TRUE(is_pdf(whole));
    const auto file = std::filesystem::path(testing::TempDir()) / "ord_damaged.pdf";
    for (std::size_t size = 0; size < whole.size(); size += 301) {
        std::ofstream(file, std::ios::binary) << whole.substr(0, size);
        if (const auto pdf = Pdf::open(file)) {
            static_cast<void>((*pdf)->render(0, 1, 0, 0, 100, 100));
            static_cast<void>((*pdf)->text(0));
        }
    }
    std::filesystem::remove(file);
    EXPECT_FALSE(Pdf::open(file));
}
