// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <chrono>
#include <expected>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

namespace ord {

// What another program writes into a pipe.
struct PipedInput {
    std::string text;
    // The program goes on, or writes very much: a file that gets all of its output. A process in
    // the background fills it, and ends when the program ends or the file is gone.
    std::filesystem::path stream;
};

// Waits this long for the end of the output. Then `from` reads from /dev/null.
PipedInput read_piped_input(int from,
                            std::chrono::milliseconds patience = std::chrono::milliseconds(500));

// Files for such output. The folder is private.
std::filesystem::path stream_folder();
// Requests of other processes can only name files in this folder.
bool is_stream_file(const std::filesystem::path& file);
// Deletes the files that no program uses any more, and makes a new one with its descriptor.
std::expected<std::pair<std::filesystem::path, int>, std::error_code> make_stream_file();
// Says that this program uses the file, until the descriptor closes.
int use_stream_file(const std::filesystem::path& file);

} // namespace ord
