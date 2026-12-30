// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace ord {

// Where the user was in a file. Offsets in bytes.
struct Place {
    std::uint64_t anchor = 0;
    std::uint64_t caret = 0;
    std::uint64_t top = 0; // of the first visible row
    bool operator==(const Place&) const = default;
};

// The places in the files that were used last. Has a hash of each path, not the path.
// Several threads can use it.
class Places {
public:
    static constexpr std::size_t most = 500;
    // $XDG_STATE_HOME/ord/places, or ~/.local/state/ord/places.
    static std::filesystem::path default_file();

    explicit Places(std::filesystem::path file) : file_(std::move(file)) {}

    std::optional<Place> find(const std::filesystem::path& of);
    void set(const std::filesystem::path& of, Place place);
    // Writes the file if there is something new. Returns false if this failed.
    bool save();

private:
    struct Entry {
        std::uint64_t hash;
        Place place;
    };
    void load();

    std::mutex mutex_;
    std::filesystem::path file_;
    std::vector<Entry> entries_; // the last used one is at the end
    bool loaded_ = false;
    bool changed_ = false;
};

} // namespace ord
