// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/moment.h"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace ord {

namespace chrono = std::chrono;

std::string DayWords::moment(chrono::local_seconds at) const {
    const auto midnight = chrono::floor<chrono::days>(at);
    return day(midnight) + ", " + time(chrono::floor<chrono::minutes>(at - midnight));
}

chrono::local_seconds to_local(chrono::sys_seconds at, const chrono::time_zone* zone) {
    return zone != nullptr ? zone->to_local(at) : chrono::local_seconds(at.time_since_epoch());
}

const chrono::time_zone* find_zone(std::string_view name) {
    try {
        return chrono::locate_zone(name);
    } catch (const std::runtime_error&) {
        return nullptr;
    }
}

namespace {

void add_with_links(PageBuilder& page, std::string_view line) {
    static constexpr std::array begins{std::string_view("https://"), std::string_view("http://"),
                                       std::string_view("mailto:")};
    while (!line.empty()) {
        std::size_t at = std::string_view::npos;
        for (const std::string_view begin : begins) {
            at = std::min(at, line.find(begin));
        }
        page.text(line.substr(0, at));
        if (at == std::string_view::npos) {
            return;
        }
        line.remove_prefix(at);
        std::size_t end = std::min(line.find_first_of(" \t<>\"\n"), line.size());
        // The end of a sentence does not belong to it, and a bracket only if it opens in it.
        while (end > 0 && (std::string_view(".,;:!?'").contains(line[end - 1]) ||
                           (line[end - 1] == ')' && !line.substr(0, end).contains('(')))) {
            --end;
        }
        const std::string target(line.substr(0, end));
        page.open("a", {{"href", target}});
        page.text(target);
        page.close("a");
        line.remove_prefix(end);
    }
}

} // namespace

void add_plain_text(PageBuilder& page, std::string_view text, bool quotes) {
    int depth = 0;
    bool open = false;
    const auto end_paragraph = [&] {
        if (open) {
            page.close("p");
            open = false;
        }
    };
    while (!text.empty()) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        std::string_view line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        if (line.ends_with('\r')) {
            line.remove_suffix(1);
        }
        int now = 0;
        while (quotes && line.starts_with('>') && now < 20) {
            line.remove_prefix(line.starts_with("> ") ? 2 : 1);
            ++now;
        }
        if (now != depth) {
            end_paragraph();
            for (; depth < now; ++depth) {
                page.open("blockquote");
            }
            for (; depth > now; --depth) {
                page.close("blockquote");
            }
        }
        if (line.find_first_not_of(" \t") == std::string_view::npos) {
            end_paragraph();
            continue;
        }
        if (open) {
            page.open("br");
        } else {
            page.open("p");
            open = true;
        }
        // Spaces at the begin of a line stay.
        const std::size_t spaces = std::min(line.find_first_not_of(' '), line.size());
        for (std::size_t i = 0; i < spaces; ++i) {
            page.text("\u00A0");
        }
        add_with_links(page, line.substr(spaces));
    }
    end_paragraph();
    for (; depth > 0; --depth) {
        page.close("blockquote");
    }
}

} // namespace ord
