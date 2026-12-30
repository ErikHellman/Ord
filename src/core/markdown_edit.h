// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/edit_commands.h"

#include <optional>

namespace ord::markdown {

// What the keys do in lists and quotes. Nothing if no caret is in one, or if all are in a code
// block: then the key does what it does in other files.

// Return: the next item, or the end of a list.
std::optional<EditPlan> new_line(const Text& text, const Selections& selections,
                                 Indentation indentation, const Language& language);
// Tab and Shift+Tab on an item without text
std::optional<EditPlan> nest(const Text& text, const Selections& selections, bool deeper);
// Backspace directly after a marker
std::optional<EditPlan> remove_marker(const Text& text, const Selections& selections);
// A web address that is pasted on selected text makes a link.
std::optional<EditPlan> paste_link(const Text& text, const Selections& selections,
                                   std::string_view pasted);

} // namespace ord::markdown
