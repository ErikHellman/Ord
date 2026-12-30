// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/office.h"
#include "core/pdf.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <fstream>
#include <iterator>

using namespace ord;
using namespace std::string_view_literals;

namespace {

class Offices : public testing::Test {
protected:
    void SetUp() override {
        if (find_libreoffice().empty() || !std::filesystem::exists(ORD_PDFIUM)) {
            GTEST_SKIP() << "without LibreOffice or PDFium";
        }
        Pdf::set_library(ORD_PDFIUM);
        set_office_tools(
            {.program = ORD_OFFICE,
             .libreoffice = {},
             .profile = std::filesystem::path(testing::TempDir()) / "ord-office-test"});
    }
    struct Result {
        OfficeResult result;
        std::size_t pages = 0;
        std::string text;
        std::filesystem::path pdf;
    };
    static Result read(const std::filesystem::path& file, const std::string& password = {}) {
        Result all{};
        all.result = with_pdf_of(file, password, {}, [&](const std::filesystem::path& made) {
            all.pdf = made;
            if (const auto pdf = Pdf::open(made)) {
                all.pages = (*pdf)->pages().size();
                all.text = (*pdf)->text(0)->text;
            }
        });
        return all;
    }
    static std::filesystem::path sample(const char* name) {
        return std::filesystem::path(ORD_SAMPLES) / "office" / name;
    }
};

} // namespace

TEST(OfficeNames, NeedTheNameAndTheBytes) {
    EXPECT_EQ(office_app("/a/Letter.DOCX", "PK\3\4..."), "Word");
    EXPECT_EQ(office_app("/a/b.xls", "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1..."sv), "Excel");
    EXPECT_EQ(office_app("/a/b.key", "PK\3\4"), "Keynote");
    EXPECT_EQ(office_app("/a/b.key", "-----BEGIN PRIVATE KEY-----"), "");
    EXPECT_EQ(office_app("/a/b.zip", "PK\3\4"), "");
    EXPECT_EQ(file_address("/a b/å%.docx"), "file:///a%20b/%C3%A5%25.docx");
}

TEST_F(Offices, BecomePages) {
    const Result letter = read(sample("letter.docx"));
    EXPECT_EQ(letter.result, OfficeResult::Done);
    EXPECT_TRUE(letter.text.contains("Hello from Ord")) << letter.text;
    EXPECT_FALSE(std::filesystem::exists(letter.pdf));
    EXPECT_FALSE(std::filesystem::exists(letter.pdf.parent_path()));
    EXPECT_FALSE(std::filesystem::exists(sample(".~lock.letter.docx#")));
    EXPECT_EQ(read(sample("slides.pptx")).pages, 2U);
    const Result sheet = read(sample("sheet.xlsx"));
    EXPECT_EQ(sheet.pages, 1U); // not cut into pages for paper
    EXPECT_TRUE(sheet.text.contains("Cell 20.60"));
}

TEST_F(Offices, AskForPasswords) {
    for (const char* name : {"locked.docx", "locked.doc"}) {
        EXPECT_EQ(read(sample(name)).result, OfficeResult::NeedsPassword) << name;
        EXPECT_EQ(read(sample(name), "no").result, OfficeResult::NeedsPassword) << name;
        const Result open = read(sample(name), "sesame");
        EXPECT_EQ(open.result, OfficeResult::Done) << name;
        EXPECT_TRUE(open.text.contains("Hello from Ord")) << name;
    }
}

TEST(OfficeNetwork, IsClosed) {
    EXPECT_EQ(std::system("\"" ORD_OFFICE "\" --test-network"), 0);
}

TEST_F(Offices, MacrosDoNotRun) {
    std::filesystem::remove("/tmp/ord-macro-ran");
    EXPECT_EQ(read(sample("macro.odt")).result, OfficeResult::Done);
    EXPECT_FALSE(std::filesystem::exists("/tmp/ord-macro-ran"));
}

TEST_F(Offices, DamagedOnesAndStops) {
    std::ifstream in(sample("letter.docx"), std::ios::binary);
    const std::string whole{std::istreambuf_iterator<char>(in), {}};
    const auto file = std::filesystem::path(testing::TempDir()) / "ord damaged.docx";
    std::ofstream(file, std::ios::binary) << whole.substr(0, 1500);
    EXPECT_EQ(read(file).result, OfficeResult::Damaged);
    std::filesystem::remove(file);
    std::stop_source stop;
    stop.request_stop();
    EXPECT_EQ(with_pdf_of(sample("letter.docx"), {}, stop.get_token(), [](const auto&) {}),
              OfficeResult::Stopped);
}
