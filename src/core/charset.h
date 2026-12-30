// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string>
#include <string_view>

namespace ord {

// Text in an old encoding, as a mail or an RTF text names it, such as "iso-8859-2" or "CP932".
// What cannot be read becomes U+FFFD, and an unknown name means Windows Latin 1.
std::string to_utf8(std::string_view bytes, std::string_view charset);

bool is_utf8(std::string_view bytes);

std::string from_base64(std::string_view text); // skips what does not belong there
std::string to_base64(std::string_view bytes);

} // namespace ord
