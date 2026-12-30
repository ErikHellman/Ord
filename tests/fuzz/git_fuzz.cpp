// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// What git writes has names of files and people from any repository.
#include "core/default_apps.h"
#include "core/git.h"
#include "core/line_diff.h"
#include "core/session.h"
#include "fuzz.h"

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    fuzz::Input input(data, size);
    switch (input.byte() % 6) {
    case 0:
        ord::parse_git_status(input.rest());
        break;
    case 1: {
        const ord::GitBlame blame = ord::parse_git_blame(input.rest());
        for (const std::uint32_t commit : blame.lines) {
            fuzz::check(commit == ord::GitBlame::none || commit < blame.commits.size());
        }
        break;
    }
    case 2:
        for (const auto& [key, value] : ord::filter_overrides(input.rest())) {
            fuzz::check(key.starts_with("filter."));
        }
        break;
    case 3:
        if (const auto session = ord::Session::decode(input.rest())) {
            fuzz::check(ord::Session::decode(session->encode()) == session);
        }
        break;
    case 4: {
        const std::map<std::string, std::string> apps{{"text/plain", "ord.desktop"}, {"a", ""}};
        const std::string changed = ord::change_default_apps(input.rest(), apps);
        fuzz::check(ord::change_default_apps(changed, apps) == changed);
        break;
    }
    default: {
        const std::string all(input.rest());
        const std::size_t middle = all.size() / 2;
        const ord::Text before(all.substr(0, middle));
        const ord::Text now(all.substr(middle));
        std::size_t old_line = 0;
        std::size_t line = 0;
        for (const ord::LineChange& change : ord::diff_lines(before, now)) {
            fuzz::check(change.old_begin - old_line == change.begin - line);
            old_line = change.old_end;
            line = change.end;
        }
        fuzz::check(ord::shown_lines(before) - old_line == ord::shown_lines(now) - line);
        break;
    }
    }
    return 0;
}
