// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ord {

// Where the program crashed or did not answer: addresses in the program and its libraries, and
// nothing of what was in the memory. CrashGuard writes it, and the next launch reads it.
struct CrashReport {
    struct Image {
        std::string name;    // of the file, without its folder
        std::string code_id; // the build ID, in hex digits
        std::uint64_t base = 0;
        std::uint64_t size = 0;
        bool operator==(const Image&) const = default;
    };
    bool freeze = false; // and not a crash
    int signal = 0;
    int milliseconds = 0;              // of the freeze
    std::int64_t time = 0;             // in seconds, as the clock says
    std::int64_t started = 0;          // the session
    std::int64_t process = 0;          // its ID
    std::string session;               // a UUID
    std::string release;               // the version of Ord
    std::vector<Image> images;         // those of the frames
    std::vector<std::uint64_t> frames; // the place of the crash first
    bool operator==(const CrashReport&) const = default;
};

// Nothing if the file is damaged. What comes after a damaged line of the lists is left out, because
// a crash can end the writing.
std::optional<CrashReport> read_crash_report(std::string_view file);

// "SIGSEGV" and "Segmentation fault". Empty for an unknown one.
std::string_view signal_name(int signal);
std::string_view signal_text(int signal);

} // namespace ord
