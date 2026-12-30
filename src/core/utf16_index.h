// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/text.h"

#include <cstddef>
#include <vector>

namespace ord {

// The places of a text in UTF-16 units, as screen readers count them. Reads the whole text once,
// and after an edit only what is around it.
class Utf16Index {
public:
    void update(const Text& text);

    std::size_t units() const { return units_; }
    // A place inside of a character or beyond the end becomes the one before it.
    std::size_t unit_at(std::size_t byte) const;
    std::size_t byte_at(std::size_t unit) const;

private:
    struct Mark {
        std::size_t byte = 0;
        std::size_t unit = 0;
    };
    Text text_;
    std::vector<Mark> marks_{Mark{}}; // sorted, and the first one is the start
    std::size_t units_ = 0;
};

} // namespace ord
