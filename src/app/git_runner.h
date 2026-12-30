// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace ord {

struct GitRun {
    std::filesystem::path folder;
    std::vector<std::string> arguments;
    std::string input;
    std::size_t most = std::size_t{32} * 1024 * 1024; // more output than this is a failure
    int seconds = 60;
};

// Runs git and gives what it writes, or nothing if it fails. Blocks, so only on another thread.
// Git connects to no server, asks nothing, does not write to the repository, and starts no
// program that the repository names.
std::optional<std::string> run_git(const GitRun& run, const std::stop_token& stop = {});

} // namespace ord
