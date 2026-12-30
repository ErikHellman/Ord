// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/html.h"
#include "fuzz.h"
#include "page_check.h"

#include <string_view>

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view text(reinterpret_cast<const char*>(data),
                                size); // NOLINT(*-reinterpret-cast)
    for (const bool styled : {false, true}) {
        ord::PageBuilder page(styled);
        ord::read_html(text, page);
        fuzz::check_page(page.finish());
    }
    return 0;
}
