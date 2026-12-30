// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace ord {

// The files in an archive, as a tree. Nothing is unpacked.
struct ArchiveTree {
    struct Node {
        std::string name;
        std::int32_t parent = -1;
        bool folder = false;
        bool link = false;
        std::uint64_t size = 0;             // unpacked. Of a folder, all that is in it.
        std::vector<std::int32_t> children; // folders first, in the order for people
    };
    std::string format; // "ZIP", "tar.gz"
    std::vector<Node> nodes;
    std::vector<std::int32_t> top;
    std::uint64_t size = 0;
    std::size_t files = 0;
    bool encrypted = false; // some files need a password
    bool more = false;      // it has more files than Ord shows
    std::string problem;    // it is damaged after the files here
};

// "zip", "tar", "gzip" and so on, by the first bytes. Empty for all others.
std::string_view archive_format(std::string_view first);

enum class ArchiveError : std::uint8_t { NoLibrary, NoArchive, Stopped };
std::expected<ArchiveTree, ArchiveError> read_archive(const std::filesystem::path& file,
                                                      const std::stop_token& stop = {});

} // namespace ord
