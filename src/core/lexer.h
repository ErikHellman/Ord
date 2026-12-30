// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/syntax.h"

namespace ord {

// Simple colors for a part of a text, without a parser: strings, numbers, comments, keywords,
// keys and tags. For formats that have no grammar, and for texts that are too large for one.
// It begins a little before the part, so a very long comment or string may look like code.
SyntaxSpans simple_spans(const Language& language, const Text& text, std::size_t begin,
                         std::size_t end);

// False for plain text, which nothing here can color.
bool has_colors(const Language& language);

} // namespace ord
