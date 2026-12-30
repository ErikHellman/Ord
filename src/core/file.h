// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/encoding.h"
#include "core/text.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <string_view>
#include <system_error>

namespace ord {

// Tells if a file is still the one that was read or saved. The default is "no file".
struct FileStamp {
    std::uint64_t device = 0;
    std::uint64_t inode = 0;
    std::uint64_t size = 0;
    std::int64_t modified_s = 0;
    std::int64_t modified_ns = 0;
    bool operator==(const FileStamp&) const = default;
};

struct FileContent {
    Text text;
    TextFormat format;
    FileStamp stamp;
    bool binary = false;
};

// Reads a whole file into memory. It is not mapped, because a map would change or
// crash when another program truncates the file.
std::expected<FileContent, std::error_code> load_file(const std::filesystem::path& path);

// Only the bytes, as they are.
std::expected<Text, std::error_code> load_bytes(const std::filesystem::path& path);

// The state on the disk now. Follows links.
FileStamp stamp_of(const std::filesystem::path& path);

struct SaveError {
    enum class Kind : std::uint8_t { System, Unencodable, ChangedOnDisk, Remote, NotRight };
    Kind kind = Kind::System;
    std::error_code code{}; // for System
    std::size_t offset = 0; // for Unencodable: the first character that has no code
                            // For Remote, the document has the reason. NotRight: the check of
                            // the new content failed, so nothing was written.
};

// Writes the text so that a crash or a full disk leaves the old file or the new one, never a
// part. Permissions, group, extended attributes and symbolic links stay. A file with several
// hard links, of another owner, or in a folder where Ord cannot make files is written in
// place, after everything that can fail before is checked.
//
// Does nothing and reports ChangedOnDisk if the file is not the `expected` one.
std::expected<FileStamp, SaveError> save_file(const std::filesystem::path& path, const Text& text,
                                              TextFormat format,
                                              const std::optional<FileStamp>& expected = {});

// The same for any content. `write` gives all bytes to `put`, in parts, and stops if that returns
// false. It can run twice, and must give the same bytes each time.
using PutBytes = std::function<bool(std::string_view)>;
using WriteContent = std::function<std::expected<void, SaveError>(const PutBytes& put)>;
std::expected<FileStamp, SaveError> save_content(const std::filesystem::path& path,
                                                 const WriteContent& write,
                                                 const std::optional<FileStamp>& expected = {});

} // namespace ord
