// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/pdf_annotations.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iterator>

using namespace ord;
using Kind = PdfAnnotation::Kind;

namespace {

std::shared_ptr<const std::string> sample(const char* name) {
    std::ifstream file(std::filesystem::path(ORD_SAMPLES) / "pdf" / name, std::ios::binary);
    return std::make_shared<const std::string>(std::istreambuf_iterator<char>(file),
                                               std::istreambuf_iterator<char>());
}

PdfAnnotations open(const char* name) {
    auto all = PdfAnnotations::open(sample(name));
    EXPECT_TRUE(all.has_value());
    return std::move(*all);
}

PdfAnnotations again(const PdfAnnotations& all) {
    auto next = PdfAnnotations::open(std::make_shared<const std::string>(all.bytes()));
    EXPECT_TRUE(next.has_value());
    return std::move(*next);
}

PdfAnnotation only(const PdfAnnotations& all, const std::string& text) {
    const auto found = std::ranges::find(all.all(), text, &PdfAnnotation::text);
    EXPECT_NE(found, all.all().end()) << text;
    return *found;
}

// The color of a place on a page, as PDFium shows the changed file
std::array<int, 3> seen(const PdfAnnotations& all, int page, float x, float y) {
    Pdf::set_library(ORD_PDFIUM);
    const auto pdf = Pdf::open(std::make_shared<const std::string>(all.file().bytes()),
                               all.is_changed() ? all.update() : PdfFile::Update());
    EXPECT_TRUE(pdf.has_value());
    if (!pdf) {
        return {};
    }
    const Pdf::Image image =
        (*pdf)->render(page, 4, static_cast<int>(x * 4), static_cast<int>(y * 4), 1, 1);
    return {image.pixels[2], image.pixels[1], image.pixels[0]};
}

std::array<int, 3> as_ints(const PdfRgb& color) {
    return {color[0], color[1], color[2]};
}

bool near(const std::array<int, 3>& a, const std::array<int, 3>& b) {
    return std::abs(a[0] - b[0]) < 6 && std::abs(a[1] - b[1]) < 6 && std::abs(a[2] - b[2]) < 6;
}

constexpr std::array white{255, 255, 255};

bool has_library() {
    return std::filesystem::exists(ORD_PDFIUM);
}

} // namespace

TEST(PdfValues, ReadsAndWritesAgain) {
    const std::string text =
        R"(<</A [1 -2.5 true null 12 0 R] /B#20C (a\(b\)\\\n\101) /D <4142>>>)";
    std::size_t at = 0;
    const auto value = read_pdf_value(text, at);
    ASSERT_TRUE(value.has_value());
    EXPECT_EQ(at, text.size());
    EXPECT_EQ((*value)["A"].array()->size(), 5U);
    EXPECT_EQ((*value)["A"].array()->at(4).ref()->number, 12U);
    EXPECT_EQ(*(*value)["B C"].string(), "a(b)\\\nA");
    EXPECT_EQ(*(*value)["D"].string(), "AB");
    std::string written;
    value->write(written);
    at = 0;
    EXPECT_EQ(read_pdf_value(written, at), value);
    for (const char* bad : {"<</A", "[1 2", "<<1 2>>", "", ">>", "[[[["}) {
        at = 0;
        EXPECT_FALSE(read_pdf_value(bad, at).has_value()) << bad;
    }
}

TEST(PdfAnnotations, ReadsThoseOfOtherPrograms) {
    const PdfAnnotations all = open("annotated.pdf");
    ASSERT_EQ(all.all().size(), 8U); // without the replies, the card and the link
    const PdfAnnotation note = only(all, "Åke😀");
    EXPECT_EQ(note.kind, Kind::Note);
    EXPECT_EQ(note.author, "Robin");
    ASSERT_EQ(note.replies.size(), 2U);
    EXPECT_EQ(note.replies[0], (PdfAnnotation::Reply{.author = "Kim", .text = "I agree"}));
    EXPECT_EQ(note.replies[1].text, "Me too");
    EXPECT_FLOAT_EQ(note.area.left, 200);
    EXPECT_FLOAT_EQ(note.area.top, 30);
    const PdfAnnotation mark = only(all, "not an object");
    EXPECT_EQ(mark.kind, Kind::Highlight);
    ASSERT_EQ(mark.lines.size(), 1U);
    EXPECT_FLOAT_EQ(mark.lines[0].bottom, 45);
    EXPECT_FALSE(mark.can_move);

    const auto drawings = [&all] {
        std::vector<PdfAnnotation> found;
        std::ranges::copy_if(all.all(), std::back_inserter(found),
                             [](const PdfAnnotation& each) { return each.kind == Kind::Drawing; });
        return found;
    }();
    ASSERT_EQ(drawings.size(), 2U);
    EXPECT_FLOAT_EQ(drawings[0].size, 4);
    EXPECT_TRUE(drawings[0].can_resize);
    EXPECT_EQ(drawings[0].strokes[0][1], (PdfPoint{50, 165}));
    EXPECT_TRUE(drawings[1].can_recolor); // both parts have one color
    EXPECT_FALSE(drawings[1].can_resize); // but not one width

    const PdfAnnotation callout = only(all, "There");
    EXPECT_FALSE(callout.can_move || callout.can_write || callout.can_recolor);
    const PdfAnnotation bold = only(all, "A bold word");
    EXPECT_TRUE(bold.can_move);
    EXPECT_FALSE(bold.can_write);
    EXPECT_FLOAT_EQ(bold.size, 14);
    EXPECT_TRUE(only(all, "Locked").locked);
    const auto stamp = std::ranges::find(all.all(), Kind::Other, &PdfAnnotation::kind);
    ASSERT_NE(stamp, all.all().end());
    EXPECT_TRUE(stamp->can_move);
    EXPECT_FALSE(stamp->can_recolor);
    EXPECT_FALSE(all.is_changed());
    EXPECT_EQ(all.bytes(), all.file().bytes());
}

TEST(PdfAnnotations, SaysWhichFilesItDoesNotChange) {
    EXPECT_EQ(PdfAnnotations::open(sample("locked.pdf")).error(), PdfLimit::Encrypted);
    EXPECT_EQ(PdfAnnotations::open(sample("signed.pdf")).error(), PdfLimit::Signed);
    EXPECT_EQ(PdfAnnotations::open(std::make_shared<const std::string>("%PDF-1.4\n")).error(),
              PdfLimit::Damaged);
    const auto copy = PdfAnnotations::unsigned_copy(sample("signed.pdf"));
    ASSERT_TRUE(copy.has_value());
    EXPECT_TRUE(PdfAnnotations::open(std::make_shared<const std::string>(*copy)).has_value());
}

TEST(PdfAnnotations, AddsEachKindAndReadsItAgain) {
    for (const char* name : {"sample.pdf", "annotated.pdf", "turned.pdf"}) {
        SCOPED_TRACE(name);
        PdfAnnotations all = open(name);
        const std::size_t before = all.all().size();
        const Pdf::Rect line{.left = 20, .top = 30, .right = 90, .bottom = 44};
        all.mark(Kind::Highlight, PdfColor::Green, {{.page = 0, .lines = {line}}});
        all.mark(Kind::Underline, PdfColor::Blue, {{.page = 0, .lines = {line, line}}});
        all.mark(Kind::Strikethrough, PdfColor::Pink, {{.page = 0, .lines = {line}}});
        const auto note = all.add_note(0, {50, 60}, PdfColor::Yellow);
        all.set_note(note, "Hej\n“Åsa” 😀");
        all.add_text_box(0, {20, 100, 90, 130}, PdfColor::Purple,
                         {.text = "Box", .size = 16, .shapes = "0 0 10 10 re f\n"});
        all.add_drawing(0, {{30, 140}, {50, 150}, {70, 130}}, 3, PdfColor::Pink);
        ASSERT_EQ(all.all().size(), before + 6);
        const PdfAnnotations next = again(all);
        EXPECT_TRUE(all.matches(all.bytes()));
        ASSERT_EQ(next.all().size(), before + 6);
        const PdfAnnotation same = only(next, "Hej\n“Åsa” 😀");
        EXPECT_EQ(same.color(), PdfColor::Yellow);
        EXPECT_NEAR(same.area.left, 50, 0.01);
        EXPECT_NEAR(same.area.bottom, 84, 0.01);
        const PdfAnnotation box = only(next, "Box");
        EXPECT_FLOAT_EQ(box.size, 16);
        EXPECT_EQ(box.color(), PdfColor::Purple);
        EXPECT_TRUE(box.can_write && box.can_recolor && box.can_move);
        const auto drawing = std::ranges::find_if(next.all(), [](const PdfAnnotation& each) {
            return each.kind == Kind::Drawing && each.color() == PdfColor::Pink;
        });
        ASSERT_NE(drawing, next.all().end());
        EXPECT_FLOAT_EQ(drawing->size, 3);
        EXPECT_NEAR(drawing->strokes[0][1].x, 50, 0.01);
        EXPECT_NEAR(drawing->strokes[0][1].y, 150, 0.01);
        EXPECT_TRUE(drawing->can_resize);
        // Nothing in the file changes but the end.
        EXPECT_TRUE(all.bytes().starts_with(all.file().bytes()));
    }
}

TEST(PdfAnnotations, ShowsAtTheRightPlaceOfATurnedPage) {
    if (!has_library()) {
        GTEST_SKIP() << "without PDFium";
    }
    PdfAnnotations all = open("turned.pdf");
    for (int page = 0; page < 4; ++page) {
        SCOPED_TRACE(page);
        all.mark(Kind::Highlight, PdfColor::Green,
                 {{.page = page, .lines = {{.left = 40, .top = 50, .right = 100, .bottom = 60}}}});
        all.mark(Kind::Underline, PdfColor::Blue,
                 {{.page = page, .lines = {{.left = 40, .top = 70, .right = 100, .bottom = 98}}}});
        all.add_drawing(page, {{20, 120}, {90, 120}}, 6, PdfColor::Pink);
        all.add_text_box(page, {20, 130, 90, 150}, PdfColor::Purple,
                         {.text = "x", .size = 12, .shapes = "0 0 10 5 re f\n"});
        all.add_note(page, {60, 5}, PdfColor::Yellow);
        const auto green = as_ints(pdf_fill(PdfColor::Green));
        EXPECT_TRUE(near(seen(all, page, 42, 52), green));
        EXPECT_TRUE(near(seen(all, page, 98, 58), green));
        EXPECT_TRUE(near(seen(all, page, 42, 62), white));
        EXPECT_TRUE(near(seen(all, page, 70, 97), as_ints(pdf_ink(PdfColor::Blue))));
        EXPECT_TRUE(near(seen(all, page, 70, 72), white));
        EXPECT_TRUE(near(seen(all, page, 50, 120), as_ints(pdf_ink(PdfColor::Pink))));
        EXPECT_TRUE(near(seen(all, page, 22, 132), as_ints(pdf_text(PdfColor::Purple))));
        EXPECT_TRUE(near(seen(all, page, 22, 140), white));
        EXPECT_TRUE(near(seen(all, page, 32, 132), white));
        EXPECT_TRUE(near(seen(all, page, 66, 10), as_ints(pdf_fill(PdfColor::Yellow))));
        EXPECT_TRUE(near(seen(all, page, 82, 8), white)); // the folded corner is at the right
    }
}

TEST(PdfAnnotations, AHighlightKeepsTheTextDark) {
    if (!has_library()) {
        GTEST_SKIP() << "without PDFium";
    }
    PdfAnnotations all = open("sample.pdf");
    all.mark(Kind::Highlight, PdfColor::Yellow,
             {{.page = 0, .lines = {{.left = 10, .top = 10, .right = 100, .bottom = 60}}}});
    // The red square of the page is below it.
    EXPECT_TRUE(near(seen(all, 0, 40, 35), {255, 0, 0}));
    EXPECT_TRUE(near(seen(all, 0, 80, 35), as_ints(pdf_fill(PdfColor::Yellow))));
}

TEST(PdfAnnotations, UndoAndRedoGoThroughAllStates) {
    PdfAnnotations all = open("annotated.pdf");
    std::vector<std::string> states{all.bytes()};
    std::vector<std::uint64_t> numbers{all.state()};
    const auto step = [&](const auto& change) {
        change();
        states.push_back(all.bytes());
        numbers.push_back(all.state());
    };
    std::uint32_t box = 0;
    step([&] { box = all.add_text_box(0, {10, 10, 80, 30}, PdfColor::Blue, {.text = "One"}); });
    step([&] { all.set_text_box(box, {10, 10, 90, 40}, {.text = "Two", .size = 20}); });
    step([&] { all.recolor(box, PdfColor::Pink); });
    step([&] { all.move(box, 5, 7); });
    step([&] { all.remove(only(all, "Åke😀").id); });
    step([&] { all.recolor(only(all, "not an object").id, PdfColor::Purple); });
    EXPECT_EQ(all.all().size(), 8U);
    EXPECT_FLOAT_EQ(all.find(box)->area.top, 17);
    EXPECT_EQ(all.find(box)->color(), PdfColor::Pink);
    for (std::size_t i = states.size() - 1; i > 0; --i) {
        EXPECT_EQ(all.undo(), std::vector{0});
        EXPECT_EQ(all.bytes(), states[i - 1]);
        EXPECT_EQ(all.state(), numbers[i - 1]);
    }
    EXPECT_TRUE(all.undo().empty());
    EXPECT_FALSE(all.is_changed());
    for (std::size_t i = 1; i < states.size(); ++i) {
        EXPECT_EQ(all.redo(), std::vector{0});
        EXPECT_EQ(all.bytes(), states[i]);
    }
    EXPECT_TRUE(all.redo().empty());
}

TEST(PdfAnnotations, ManyChangesCanBeOneStep) {
    PdfAnnotations all = open("sample.pdf");
    all.begin_step();
    const auto note = all.add_note(2, {10, 10}, PdfColor::Green);
    for (const char* text : {"a", "ab", "abc"}) {
        all.set_note(note, text);
        EXPECT_TRUE(all.is_changed());
    }
    all.end_step();
    all.begin_step();
    const auto empty = all.add_note(1, {10, 10}, PdfColor::Green);
    all.remove(empty);
    all.end_step();
    EXPECT_EQ(all.undo(), std::vector{2});
    EXPECT_TRUE(all.all().empty());
    EXPECT_FALSE(all.is_changed());
}

TEST(PdfAnnotations, ADeletedNoteIsGoneFromTheFile) {
    PdfAnnotations all = open("annotated.pdf");
    // This one is an object of its own, so nobody can find it in the bytes.
    ASSERT_TRUE(all.file().bytes().contains("(Robin)"));
    all.remove(only(all, "Åke😀").id);
    EXPECT_FALSE(all.bytes().contains("(Robin)"));
    const PdfAnnotations next = again(all);
    EXPECT_EQ(next.all().size(), 7U);
    for (const PdfAnnotation& each : next.all()) {
        EXPECT_TRUE(each.replies.empty()); // They went with it.
        EXPECT_NE(each.text, "I agree");
    }
}

TEST(PdfAnnotations, StaysOnThePage) {
    PdfAnnotations all = open("turned.pdf");
    const auto note = all.add_note(1, {1000, 1000}, PdfColor::Blue);
    const auto size = [&] { return all.find(note)->area; };
    EXPECT_FLOAT_EQ(size().right, 240); // It is turned, so its height shows as the width.
    EXPECT_FLOAT_EQ(size().bottom, 160);
    all.move(note, -500, 20);
    EXPECT_FLOAT_EQ(size().left, 0);
    EXPECT_FLOAT_EQ(size().bottom, 160);
}

TEST(PdfAnnotations, ChangesTheLookOfOtherPrograms) {
    if (!has_library()) {
        GTEST_SKIP() << "without PDFium";
    }
    PdfAnnotations all = open("annotated.pdf");
    const auto drawing = std::ranges::find(all.all(), Kind::Drawing, &PdfAnnotation::kind)->id;
    EXPECT_TRUE(near(seen(all, 0, 50, 165), {255, 0, 0}));
    all.recolor(drawing, PdfColor::Green);
    EXPECT_TRUE(near(seen(all, 0, 50, 165), as_ints(pdf_ink(PdfColor::Green))));
    all.set_width(drawing, 6);
    EXPECT_FLOAT_EQ(again(all).find(drawing)->size, 6);
    EXPECT_TRUE(near(seen(all, 0, 50, 165), as_ints(pdf_ink(PdfColor::Green))));
    all.move(drawing, 100, 100);
    EXPECT_TRUE(near(seen(all, 0, 150, 265), as_ints(pdf_ink(PdfColor::Green))));
    EXPECT_TRUE(near(seen(all, 0, 50, 165), white));
    const auto stamp = std::ranges::find(all.all(), Kind::Other, &PdfAnnotation::kind)->id;
    all.recolor(stamp, PdfColor::Pink); // It cannot.
    EXPECT_TRUE(near(seen(all, 0, 230, 180), {0, 255, 0}));
}

TEST(PdfPen, ANewPointChangesOnlyTheEnd) {
    PdfPen pen;
    EXPECT_TRUE(pen.add({10, 10}));
    EXPECT_FALSE(pen.add({10.1F, 10.1F}));
    EXPECT_EQ(PdfPen::curves(pen.points()).size(), 1U); // a dot
    std::vector<PdfPen::Curve> before;
    for (const PdfPoint point : {PdfPoint{20, 14}, PdfPoint{30, 30}, PdfPoint{44, 31}}) {
        EXPECT_TRUE(pen.add(point));
        const auto now = PdfPen::curves(pen.points());
        EXPECT_EQ(now.front().from, (PdfPoint{10, 10}));
        EXPECT_EQ(now.back().to, point);
        for (std::size_t i = 0; i + 1 < before.size(); ++i) {
            EXPECT_EQ(now[i].to, before[i].to);
        }
        before = now;
    }
}

TEST(PdfColors, CanBeRead) {
    const auto light = [](const PdfRgb& color) {
        const auto part = [](std::uint8_t value) {
            const double at = value / 255.0;
            return at <= 0.03928 ? at / 12.92 : std::pow((at + 0.055) / 1.055, 2.4);
        };
        return (0.2126 * part(color[0])) + (0.7152 * part(color[1])) + (0.0722 * part(color[2]));
    };
    for (int i = 0; i < pdf_colors; ++i) {
        const auto color = static_cast<PdfColor>(i);
        EXPECT_GE((light(pdf_fill(color)) + 0.05) / 0.05, 12) << i;
        EXPECT_GE(1.05 / (light(pdf_ink(color)) + 0.05), 3) << i;
        EXPECT_GE(1.05 / (light(pdf_text(color)) + 0.05), 5.5) << i;
    }
}
