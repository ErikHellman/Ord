// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/markdown.h"
#include "fuzz.h"
#include "page_check.h"

#include <string_view>

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view text(reinterpret_cast<const char*>(data),
                                size); // NOLINT(*-reinterpret-cast)
    fuzz::check_page(ord::read_markdown(text));
    return 0;
}
