// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/file.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace ord {

// The bytes of a file of any size. They stay on the disk, and only changes are in memory. A change
// replaces bytes, so the length never changes. A copy is a cheap snapshot for another thread.
class HexFile {
public:
    static std::expected<HexFile, std::error_code> open(const std::filesystem::path& file);

    std::uint64_t size() const { return size_; }
    const FileStamp& stamp() const { return stamp_; }
    // With the changes. Shorter at the end, or if the file on the disk is shorter now.
    std::string read(std::uint64_t offset, std::size_t count) const;

    // Bytes after the end are left out. Changes that follow each other in the same run of typing
    // are one step for undo().
    void replace(std::uint64_t offset, std::string_view bytes, bool new_step = true);
    // The place of the bytes that came back
    std::optional<std::uint64_t> undo();
    std::optional<std::uint64_t> redo();
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }
    // Those of `other` that are different here. The steps for undo() come with them.
    void take_changes(const HexFile& other);
    // Differs from the file. A byte that is typed again as it was does not count.
    bool is_modified() const { return !changes_.empty(); }
    bool is_changed(std::uint64_t offset) const { return changes_.contains(offset); }

    // The first place at or after `from`, or the last one before it. Starts again at the other
    // end. `match_case` is of use only for text.
    struct Query {
        std::string bytes;
        bool match_case = true;
    };
    std::optional<std::uint64_t> find(const Query& query, std::uint64_t from, bool forward,
                                      const std::stop_token& stop = {}) const;

    // Writes all bytes in one step, as save_file() does. The new file must be opened again.
    std::expected<FileStamp, SaveError> save(const std::filesystem::path& file,
                                             const std::optional<FileStamp>& expected = {}) const;

private:
    class Descriptor;
    struct Step {
        std::uint64_t offset = 0;
        std::string before;
        std::string after;
    };
    HexFile(std::shared_ptr<const Descriptor> file, std::uint64_t size, FileStamp stamp)
        : file_(std::move(file)), size_(size), stamp_(stamp) {}
    std::string readDisk(std::uint64_t offset, std::size_t count) const;
    void put(std::uint64_t offset, std::string_view bytes);

    std::shared_ptr<const Descriptor> file_;
    std::uint64_t size_ = 0;
    FileStamp stamp_;
    std::map<std::uint64_t, char> changes_;
    std::vector<Step> undo_;
    std::vector<Step> redo_;
};

// "FF D8 ff", "ffd8ff" or "0xFF 0xD8". Nothing if it is not whole bytes.
std::optional<std::string> parse_hex_bytes(std::string_view text);
// A number, or hex with 0x or with an h at its end
std::optional<std::uint64_t> parse_offset(std::string_view text);
// "FF D8 FF"
std::string hex_text(std::string_view bytes);
// The bytes as they show in the text column: a dot for all that is not printable ASCII
std::string printable_text(std::string_view bytes);

} // namespace ord
