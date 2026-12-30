// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/page.h"

#include <string>
#include <string_view>

namespace ord {

// With characters in place of entities such as &amp;
std::string without_entities(std::string_view text);

// Gives the tags and the text of a part of HTML to the builder. Scripts and styles are left out.
void read_html(std::string_view html, PageBuilder& page);

} // namespace ord
