// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// What git writes, and where its files are. Nothing here starts git.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ord {

enum class GitMark : std::uint8_t { None, Untracked, Added, Changed, Conflict };

// Of "git status --porcelain=v2 --branch -z"
struct GitState {
    std::string branch; // empty without one
    std::string commit; // empty before the first one
    bool dirty = false;
    // From the root of the repository. A new folder has a '/' at its end, and its files are not
    // in the list. A deleted file counts as changed.
    std::map<std::string, GitMark> marks;
    bool operator==(const GitState&) const = default;
};
GitState parse_git_status(std::string_view output);

// Of "git blame --porcelain"
struct GitBlame {
    struct Commit {
        std::string hash;
        std::string author;
        std::string mail;
        std::int64_t time = 0; // in seconds since 1970
        std::string summary;
        bool committed() const { return hash.find_first_not_of('0') != std::string::npos; }
        bool operator==(const Commit&) const = default;
    };
    static constexpr std::uint32_t none = UINT32_MAX;

    std::vector<Commit> commits;
    std::vector<std::uint32_t> lines; // an index of `commits` for each line, or none
    std::uint32_t commitOfLine(std::size_t line) const {
        return line < lines.size() ? lines[line] : none;
    }
};
GitBlame parse_git_blame(std::string_view output);

// The keys and values that stop the filters which the repository names, and keep those of the user.
// `config` is the output of "git config -z --show-scope --get-regexp ^filter\.".
std::vector<std::pair<std::string, std::string>> filter_overrides(std::string_view config);

struct GitPlace {
    std::filesystem::path root;
    std::filesystem::path git; // the folder with HEAD and the index
    bool operator==(const GitPlace&) const = default;
};
// The repository that this file or folder is in
std::optional<GitPlace> find_repository(std::filesystem::path path);

} // namespace ord
