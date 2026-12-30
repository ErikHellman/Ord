// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
//
// Changes the annotations of random PDFs. A file that Ord writes must always be one that it reads.
#include "core/pdf_annotations.h"
#include "fuzz.h"

#include <algorithm>
#include <array>

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using ord::PdfAnnotation;
    using ord::PdfAnnotations;
    fuzz::Input input(data, size);
    std::array<std::uint8_t, 6> steps{};
    for (std::uint8_t& step : steps) {
        step = input.byte();
    }
    const auto bytes = std::make_shared<const std::string>(input.rest());
    auto all = PdfAnnotations::open(bytes);
    if (!all) {
        if (all.error() == ord::PdfLimit::Signed) {
            PdfAnnotations::unsigned_copy(bytes);
        }
        return 0;
    }
    const std::size_t pages = all->file().pages().size();
    fuzz::check(pages > 0);
    for (const std::uint8_t step : steps) {
        const auto color = static_cast<ord::PdfColor>(step % 5);
        const int page = static_cast<int>((step / 8) % pages);
        const auto x = static_cast<float>(step);
        const std::uint32_t id = all->all().empty() ? 0 : all->all()[step % all->all().size()].id;
        switch (step % 13) {
        case 0:
            all->mark(PdfAnnotation::Kind::Highlight, color,
                      {{.page = page, .lines = {{x, x, x + 9, x + 5}, {x, x + 9, x + 5, x + 20}}}});
            break;
        case 1:
            all->mark(PdfAnnotation::Kind::Underline, color,
                      {{.page = page, .lines = {{x, x, x + 9, x + 5}}}});
            break;
        case 2:
            all->set_note(all->add_note(page, {x, x}, color), "Å 😀\n(");
            break;
        case 3:
            all->add_text_box(page, {x, x, x + 20, x + 20}, color, {.text = "text", .shapes = "n"});
            break;
        case 4:
            all->add_drawing(page, {{x, x}, {x + 3, x}, {x + 5, x + 9}}, 3, color);
            break;
        case 5:
        case 6:
            all->remove(id);
            break;
        case 7:
        case 8:
            all->recolor(id, color);
            break;
        case 9:
            all->move(id, x - 100, 3);
            break;
        case 10:
            all->set_width(id, x + 1);
            break;
        case 11:
            all->set_text_box(id, {1, 2, 30, 40}, {.text = "new", .shapes = "n"});
            break;
        default:
            all->set_note(id, "new");
        }
    }
    const std::string after = all->bytes();
    fuzz::check(after.size() >= bytes->size());
    if (all->is_changed()) {
        const auto again = PdfAnnotations::open(std::make_shared<const std::string>(after));
        fuzz::check(again.has_value());
        fuzz::check(again->file().pages().size() == pages);
    }
    int count = 0;
    while (!all->undo().empty()) {
        ++count;
    }
    fuzz::check(!all->is_changed());
    fuzz::check(all->bytes() == *bytes);
    while (!all->redo().empty()) {
        --count;
    }
    fuzz::check(count == 0);
    fuzz::check(all->bytes().size() == after.size());
    return 0;
}
