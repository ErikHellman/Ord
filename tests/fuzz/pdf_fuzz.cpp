// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
//
// PDFium has fuzz tests of its own, so this one is for the code of Ord around it.
#include "core/file_kind.h"
#include "core/pdf.h"
#include "fuzz.h"

#include <algorithm>

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    static const fuzz::Folder folder;
    ord::Pdf::set_library(ORD_PDFIUM);
    const std::string_view bytes = fuzz::Input(data, size).rest();
    if (!ord::is_pdf(bytes)) {
        return -1;
    }
    folder.write("pdf", bytes);
    const auto pdf = ord::Pdf::open(folder.path() / "pdf");
    if (!pdf) {
        return 0;
    }
    const int pages = std::min(3, static_cast<int>((*pdf)->pages().size()));
    for (int page = 0; page < pages; ++page) {
        const auto text = (*pdf)->text(page);
        fuzz::check(text->begins.size() == text->areas.size());
        fuzz::check(std::ranges::is_sorted(text->begins));
        for (const auto& link : text->links) {
            fuzz::check(link.page < static_cast<int>((*pdf)->pages().size()));
            fuzz::check(link.page >= 0 || !link.target.empty());
        }
        const auto image = (*pdf)->render(page, 0.5, 0, 0, 200, 200);
        fuzz::check(image.pixels.size() == std::size_t{200} * 200 * 4);
    }
    return 0;
}
