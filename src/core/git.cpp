// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/git.h"

#include "core/file.h"

#include <algorithm>
#include <charconv>
#include <unordered_map>

namespace ord {
namespace {

// Takes the text up to the next separator.
std::string_view take(std::string_view& rest, char separator) {
    const std::size_t end = std::min(rest.find(separator), rest.size());
    const std::string_view part = rest.substr(0, end);
    rest.remove_prefix(std::min(end + 1, rest.size()));
    return part;
}

template <typename Number>
Number to_number(std::string_view text) {
    Number value{};
    std::from_chars(text.data(), text.data() + text.size(), value);
    return value;
}

bool is_hash(std::string_view text) {
    return text.size() >= 40 &&
           text.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

} // namespace

GitState parse_git_status(std::string_view output) {
    GitState state;
    while (!output.empty()) {
        std::string_view entry = take(output, '\0');
        if (entry.empty()) {
            continue;
        }
        const std::string_view kind = take(entry, ' ');
        if (kind == "#") {
            const std::string_view name = take(entry, ' ');
            if (name == "branch.head" && entry != "(detached)") {
                state.branch = entry;
            } else if (name == "branch.oid" && entry != "(initial)") {
                state.commit = entry;
            }
            continue;
        }
        GitMark mark = GitMark::None;
        if (kind == "?") {
            mark = GitMark::Untracked;
        } else if (kind == "1" || kind == "2" || kind == "u") {
            const std::string_view letters = take(entry, ' ');
            // The path is after the last of these fields.
            const int fields = kind == "1" ? 6 : kind == "2" ? 7 : 8;
            for (int i = 0; i < fields; ++i) {
                take(entry, ' ');
            }
            if (kind == "2") {
                take(output, '\0'); // the old name
            }
            // A new file, or a renamed one
            mark = kind == "u"                                                   ? GitMark::Conflict
                   : kind == "2" || (!letters.empty() && letters.front() == 'A') ? GitMark::Added
                                                                                 : GitMark::Changed;
        }
        if (mark != GitMark::None && !entry.empty()) {
            state.dirty = true;
            state.marks.emplace(entry, mark);
        }
    }
    return state;
}

GitBlame parse_git_blame(std::string_view output) {
    GitBlame blame;
    std::unordered_map<std::string_view, std::uint32_t> known;
    std::uint32_t current = GitBlame::none;
    while (!output.empty()) {
        std::string_view line = take(output, '\n');
        if (line.starts_with('\t')) { // the text of the line, which ends its entry
            blame.lines.push_back(current);
            continue;
        }
        const std::string_view key = take(line, ' ');
        if (is_hash(key)) {
            const auto [place, added] =
                known.try_emplace(key, static_cast<std::uint32_t>(blame.commits.size()));
            if (added) {
                blame.commits.push_back(
                    {.hash = std::string(key), .author = {}, .mail = {}, .summary = {}});
            }
            current = place->second;
        } else if (current != GitBlame::none) {
            GitBlame::Commit& commit = blame.commits[current];
            if (key == "author") {
                commit.author = line;
            } else if (key == "author-mail") {
                if (line.starts_with('<') && line.ends_with('>')) {
                    line = line.substr(1, line.size() - 2);
                }
                commit.mail = line;
            } else if (key == "author-time") {
                commit.time = to_number<std::int64_t>(line);
            } else if (key == "summary") {
                commit.summary = line;
            }
        }
    }
    return blame;
}

std::vector<std::pair<std::string, std::string>> filter_overrides(std::string_view config) {
    struct Value {
        std::string user;
        bool local = false;
    };
    std::map<std::string, Value> filters;
    while (!config.empty()) {
        const std::string_view scope = take(config, '\0');
        std::string_view value = take(config, '\0');
        const std::string_view key = take(value, '\n');
        if (!key.starts_with("filter.")) {
            continue;
        }
        Value& entry = filters[std::string(key)];
        if (scope == "local" || scope == "worktree") {
            entry.local = true;
        } else {
            entry.user = value;
        }
    }
    std::vector<std::pair<std::string, std::string>> options;
    for (const auto& [key, value] : filters) {
        if (!value.local) {
            continue;
        }
        const bool required = key.ends_with(".required");
        options.emplace_back(key, required && value.user.empty() ? "false" : value.user);
    }
    return options;
}

std::optional<GitPlace> find_repository(std::filesystem::path path) {
    std::error_code error;
    for (;;) {
        const std::filesystem::path git = path / ".git";
        const auto status = std::filesystem::status(git, error);
        if (std::filesystem::is_directory(status)) {
            return GitPlace{.root = path, .git = git};
        }
        if (std::filesystem::is_regular_file(status)) { // of a worktree or a submodule
            const auto content = load_bytes(git);
            std::string link = content ? content->substr(0, 8192) : std::string();
            constexpr std::string_view prefix = "gitdir: ";
            if (link.starts_with(prefix)) {
                link = link.substr(prefix.size(), link.find_first_of("\r\n") - prefix.size());
                return GitPlace{.root = path, .git = (path / link).lexically_normal()};
            }
        }
        if (!path.has_relative_path()) {
            return std::nullopt;
        }
        path = path.parent_path();
    }
}

} // namespace ord
