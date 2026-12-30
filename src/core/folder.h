// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <expected>
#include <filesystem>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace ord {

struct FolderEntry {
    std::string name;
    bool folder = false; // also a link to one
    bool link = false;
    bool operator==(const FolderEntry&) const = default;
};

// The order of names for people: letter case does not matter, and "file2" is before "file10".
bool name_before(std::string_view a, std::string_view b);

// ".git" and similar
bool is_hidden_from_people(std::string_view name);
// Folders first, then files
void sort_for_people(std::vector<FolderEntry>& entries);

// The content of a folder: folders first, then files. Without ".git" and similar.
std::expected<std::vector<FolderEntry>, std::error_code>
list_folder(const std::filesystem::path& folder);

// Such as node_modules and build
bool holds_work_of_tools(std::string_view folder_name);

// All that is in a folder and the folders in it, in the order of a tree. Skips folders that hold
// the work of tools, such as node_modules and build. Does not go through links.
struct FolderIndex {
    struct Entry {
        std::string path; // from the folder, with '/'
        bool folder = false;
        bool operator==(const Entry&) const = default;
    };
    std::vector<Entry> entries;
    bool more = false; // there are more files than the limit
};
FolderIndex index_folder(const std::filesystem::path& folder, std::size_t limit,
                         const std::stop_token& stop = {});

// Makes an empty file. Fails if the name exists.
std::error_code create_file(const std::filesystem::path& file);
// Never replaces a file.
std::error_code rename_file(const std::filesystem::path& from, const std::filesystem::path& to);

} // namespace ord
