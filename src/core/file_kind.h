// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <string_view>

namespace ord {

// Enough of the beginning of a file for the functions here
constexpr std::size_t file_kind_bytes = 4096;

// The picture format of a file, by its first bytes and never by its name: "png", "jpeg" and so on,
// as the readers of Qt call them. Empty for all other files.
std::string_view picture_format(std::string_view first);

// The format of a video or a sound, as the status bar shows it: "MPEG-4", "MP3". Empty for others.
std::string_view media_format(std::string_view first);

// A PDF. A small one can look like text, but nobody wants to read it so.
bool is_pdf(std::string_view first);

} // namespace ord
