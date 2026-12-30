// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/animated_png.h"
#include "core/file_kind.h"
#include "fuzz.h"

#include <string_view>

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view bytes(reinterpret_cast<const char*>(data), // NOLINT(*-reinterpret-cast)
                                 size);
    static_cast<void>(ord::picture_format(bytes));
    if (const auto animation = ord::read_animated_png(bytes)) {
        fuzz::check(!animation->frames.empty());
        for (const auto& frame : animation->frames) {
            fuzz::check(frame.x + std::uint64_t{frame.width} <= animation->width);
            fuzz::check(frame.y + std::uint64_t{frame.height} <= animation->height);
        }
    }
    return 0;
}
