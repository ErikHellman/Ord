// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/indentation.h"
#include "fuzz.h"

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    fuzz::Input input(data, size);
    const std::string_view path = input.bytes(input.number(40));
    ord::EditorConfig config;
    ord::add_editorconfig(input.rest(), path, config);
    if (const auto indentation = config.indentation()) {
        fuzz::check(indentation->width >= 1 && indentation->width <= ord::widest_indentation);
    }
    ord::matches_glob(input.rest(), path);
    if (const auto found = ord::detect_indentation(ord::Text(input.rest()))) {
        fuzz::check(found->width >= 1 && found->width <= ord::widest_indentation);
    }
    return 0;
}
