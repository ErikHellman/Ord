// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/moment.h"
#include "core/page.h"

#include <map>
#include <string>
#include <string_view>

namespace ord {

struct Mail {
    Page page;
    // The bytes of pictures in the mail, by their name after "cid:"
    std::map<std::string, std::string> pictures;
};

// The subject, the people, the date, the message and the names of the attachments
Mail read_mail(std::string_view text, const DayWords& words);

} // namespace ord
