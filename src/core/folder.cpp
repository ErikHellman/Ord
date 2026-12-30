// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/folder.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ord {
namespace {

// Never of interest
constexpr std::array<std::string_view, 5> hidden{".git", ".hg", ".svn", ".jj", ".DS_Store"};
// Made by tools. They show in the tree, but the search does not go into them.
constexpr std::array<std::string_view, 24> skipped{"node_modules",  "bower_components",
                                                   "build",         "dist",
                                                   "target",        "out",
                                                   "vendor",        "Pods",
                                                   "DerivedData",   "__pycache__",
                                                   "venv",          ".venv",
                                                   ".tox",          ".gradle",
                                                   ".idea",         ".cache",
                                                   ".next",         ".nuxt",
                                                   ".terraform",    ".mypy_cache",
                                                   ".ruff_cache",   ".pytest_cache",
                                                   ".parcel-cache", ".build"};

bool is_digit(char character) {
    return character >= '0' && character <= '9';
}

char lower(char character) {
    return character >= 'A' && character <= 'Z' ? static_cast<char>(character + ('a' - 'A'))
                                                : character;
}

// Takes a number without its leading zeros from the start of `text`.
std::string_view take_number(std::string_view& text) {
    std::size_t end = 0;
    while (end < text.size() && is_digit(text[end])) {
        ++end;
    }
    std::string_view number = text.substr(0, end);
    text.remove_prefix(end);
    number.remove_prefix(std::min(number.find_first_not_of('0'), number.size()));
    return number;
}

int compare_names(std::string_view a, std::string_view b) {
    while (!a.empty() && !b.empty()) {
        if (is_digit(a.front()) && is_digit(b.front())) {
            const std::string_view first = take_number(a);
            const std::string_view second = take_number(b);
            if (first.size() != second.size()) {
                return first.size() < second.size() ? -1 : 1;
            }
            if (const int order = first.compare(second); order != 0) {
                return order;
            }
            continue;
        }
        const auto first = static_cast<unsigned char>(lower(a.front()));
        const auto second = static_cast<unsigned char>(lower(b.front()));
        if (first != second) {
            return first < second ? -1 : 1;
        }
        a.remove_prefix(1);
        b.remove_prefix(1);
    }
    return a.empty() ? (b.empty() ? 0 : -1) : 1;
}

void index_into(FolderIndex& index, std::size_t& files, const std::filesystem::path& folder,
                const std::string& prefix, std::size_t limit, const std::stop_token& stop) {
    const auto entries = list_folder(folder);
    if (!entries) {
        return;
    }
    for (const FolderEntry& entry : *entries) {
        if (stop.stop_requested() || index.more) {
            return;
        }
        if (!entry.folder && files == limit) {
            index.more = true;
            return;
        }
        index.entries.push_back({.path = prefix + entry.name, .folder = entry.folder});
        if (!entry.folder) {
            ++files;
        } else if (!entry.link && !holds_work_of_tools(entry.name)) {
            index_into(index, files, folder / entry.name, prefix + entry.name + '/', limit, stop);
        }
    }
}

} // namespace

bool holds_work_of_tools(std::string_view folder_name) {
    return std::ranges::contains(skipped, folder_name);
}

bool name_before(std::string_view a, std::string_view b) {
    const int order = compare_names(a, b);
    return order != 0 ? order < 0 : a < b;
}

bool is_hidden_from_people(std::string_view name) {
    return std::ranges::contains(hidden, name);
}

void sort_for_people(std::vector<FolderEntry>& entries) {
    std::ranges::sort(entries, [](const FolderEntry& a, const FolderEntry& b) {
        return a.folder != b.folder ? a.folder : name_before(a.name, b.name);
    });
}

std::expected<std::vector<FolderEntry>, std::error_code>
list_folder(const std::filesystem::path& folder) {
    std::error_code error;
    std::vector<FolderEntry> entries;
    std::filesystem::directory_iterator next(folder, error);
    for (; !error && next != std::filesystem::directory_iterator(); next.increment(error)) {
        std::string name = next->path().filename().string();
        if (is_hidden_from_people(name)) {
            continue;
        }
        std::error_code ignored; // a link to nothing is a file
        entries.push_back({.name = std::move(name),
                           .folder = next->is_directory(ignored),
                           .link = next->is_symlink(ignored)});
    }
    if (error) {
        return std::unexpected(error);
    }
    sort_for_people(entries);
    return entries;
}

FolderIndex index_folder(const std::filesystem::path& folder, std::size_t limit,
                         const std::stop_token& stop) {
    FolderIndex index;
    std::size_t files = 0;
    index_into(index, files, folder, {}, limit, stop);
    return index;
}

std::error_code create_file(const std::filesystem::path& file) {
    constexpr mode_t mode = S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP | S_IROTH | S_IWOTH;
    const int made = ::open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode);
    if (made < 0) {
        return {errno, std::generic_category()};
    }
    ::close(made);
    return {};
}

std::error_code rename_file(const std::filesystem::path& from, const std::filesystem::path& to) {
    if (::renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE) == 0) {
        return {};
    }
    if (errno != EINVAL && errno != ENOSYS) {
        return {errno, std::generic_category()};
    }
    // This file system cannot refuse to replace a file, so look first.
    std::error_code error;
    if (std::filesystem::exists(std::filesystem::symlink_status(to, error))) {
        return std::make_error_code(std::errc::file_exists);
    }
    std::filesystem::rename(from, to, error);
    return error;
}

} // namespace ord
