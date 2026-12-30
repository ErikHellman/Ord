// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ord {

// The windows and tabs, for the next launch.
struct Session {
    struct Window {
        std::filesystem::path folder; // empty without a sidebar
        std::vector<std::filesystem::path> files;
        std::size_t current = 0;           // an index in files
        std::optional<std::size_t> beside; // the file on the other side of a split
        bool beside_is_left = false;
        double split = 0.5; // the part of the left side
        int width = 0;
        int height = 0;
        bool maximized = false;
        bool operator==(const Window&) const = default;
    };
    std::vector<Window> windows; // the last one was in front
    bool operator==(const Session&) const = default;

    std::string encode() const;
    static std::optional<Session> decode(std::string_view bytes);
};

// Which folders were open in the sidebar of the folders that were used last. Several threads can
// use it.
class OpenFolders {
public:
    static constexpr std::size_t most = 50;
    static constexpr std::size_t most_in_one = 100;

    explicit OpenFolders(std::filesystem::path file) : file_(std::move(file)) {}

    std::vector<std::string> find(const std::filesystem::path& root);
    void set(const std::filesystem::path& root, std::vector<std::string> open);
    void clear();
    // Writes the file if there is something new. Returns false if this failed.
    bool save();

private:
    struct Entry {
        std::string root;
        std::vector<std::string> open;
    };
    void load();

    std::mutex mutex_;
    std::filesystem::path file_;
    std::vector<Entry> entries_; // the last used one is at the end
    bool loaded_ = false;
    bool changed_ = false;
};

} // namespace ord
