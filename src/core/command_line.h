// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ord {

// A file to open. Lines and columns start at 1, and 0 means "where it was the last time".
struct Target {
    std::filesystem::path file; // absolute
    std::size_t line = 0;
    std::size_t column = 0;
    bool operator==(const Target&) const = default;
};

// What the command asks the program to do. Another process can send it.
struct OpenRequest {
    std::vector<Target> targets;
    std::optional<std::string> text; // from standard input
    std::filesystem::path stream;    // the output of a program that goes on, see piped_input.h
    std::string activation_token;    // lets the window come to the front
    bool new_window = false;
    bool wait = false;
    bool operator==(const OpenRequest&) const = default;

    std::string encode() const;
    static std::optional<OpenRequest> decode(std::string_view bytes);
};

struct CommandLine {
    OpenRequest request;
    bool read_input = false; // "-"
    bool help = false;
    bool version = false;
    bool separate = false; // does not use an Ord that runs already
    std::optional<bool> dark;
    std::string error; // empty if the arguments are right
};

extern const std::string_view command_line_help;

// The arguments without the name of the program. Paths are relative to `folder`.
CommandLine parse_command_line(std::span<const char* const> arguments,
                               const std::filesystem::path& folder);

} // namespace ord
