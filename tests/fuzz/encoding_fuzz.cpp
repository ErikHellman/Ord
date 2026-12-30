// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// Any file must come back with exactly the same bytes.
#include "core/encoding.h"
#include "fuzz.h"

#include <cstring>
#include <memory>

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::shared_ptr<char[]> copy(new char[size + 1]);
    std::memcpy(copy.get(), data, size);
    const ord::DecodedText decoded =
        ord::decode_text(std::shared_ptr<const char>(copy, copy.get()), size);
    std::string written;
    const auto result = ord::encode_text(decoded.text, decoded.format, [&](std::string_view part) {
        written += part;
        return true;
    });
    fuzz::check(result.has_value());
    fuzz::check(written == std::string_view(copy.get(), size));
    fuzz::check(ord::with_plain_line_breaks(decoded.text).str().find('\r') == std::string::npos);
    return 0;
}
