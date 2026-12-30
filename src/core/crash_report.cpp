// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/crash_report.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <csignal>
#include <system_error>

namespace ord {
namespace {

constexpr std::size_t most_lines = 400;

struct Signal {
    int number;
    std::string_view name;
    std::string_view text;
};
constexpr std::array signals{
    Signal{.number = SIGSEGV, .name = "SIGSEGV", .text = "Segmentation fault"},
    Signal{.number = SIGBUS, .name = "SIGBUS", .text = "Bus error"},
    Signal{.number = SIGILL, .name = "SIGILL", .text = "Illegal instruction"},
    Signal{.number = SIGFPE, .name = "SIGFPE", .text = "Arithmetic error"},
    Signal{.number = SIGABRT, .name = "SIGABRT", .text = "Aborted"},
    Signal{.number = SIGTRAP, .name = "SIGTRAP", .text = "Trap"},
    Signal{.number = SIGSYS, .name = "SIGSYS", .text = "Bad system call"},
};

// The next word of a line
std::string_view take(std::string_view& line) {
    const std::size_t end = std::min(line.find(' '), line.size());
    const std::string_view word = line.substr(0, end);
    line.remove_prefix(std::min(end + 1, line.size()));
    return word;
}

template <typename Number>
bool read(std::string_view word, Number& number, int base = 10) {
    const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), number, base);
    return error == std::errc() && end == word.data() + word.size();
}

bool has_only(std::string_view word, std::string_view allowed) {
    return !word.empty() && word.find_first_not_of(allowed) == std::string_view::npos;
}

constexpr std::string_view hex_digits = "0123456789abcdef";
constexpr std::string_view name_letters =
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._+-";

} // namespace

std::string_view signal_name(int signal) {
    const auto* const found = std::ranges::find(signals, signal, &Signal::number);
    return found != signals.end() ? found->name : std::string_view();
}

std::string_view signal_text(int signal) {
    const auto* const found = std::ranges::find(signals, signal, &Signal::number);
    return found != signals.end() ? found->text : std::string_view();
}

std::optional<CrashReport> read_crash_report(std::string_view file) {
    CrashReport report;
    bool right = false;
    for (std::size_t count = 0; count < most_lines && !file.empty(); ++count) {
        const std::size_t end = file.find('\n');
        if (end == std::string_view::npos) {
            break; // the rest of this line is missing
        }
        std::string_view line = file.substr(0, end);
        file.remove_prefix(end + 1);
        if (count == 0) {
            if (line != "ord-crash 1") {
                return std::nullopt;
            }
            continue;
        }
        const std::string_view kind = take(line);
        if (kind == "signal") {
            right = read(line, report.signal) && !signal_name(report.signal).empty();
        } else if (kind == "freeze") {
            report.freeze = true;
            right = read(line, report.milliseconds) && report.milliseconds >= 0;
        } else if (kind == "time") {
            right = right && read(line, report.time) && report.time >= 0;
        } else if (kind == "started") {
            right = right && read(line, report.started) && report.started >= 0;
        } else if (kind == "process") {
            right = right && read(line, report.process) && report.process > 0;
        } else if (kind == "session") {
            right = right && line.size() == 36 && has_only(line, "0123456789abcdef-");
            report.session = line;
        } else if (kind == "release") {
            right = right && line.size() < 30 && has_only(line, name_letters);
            report.release = line;
        } else if (kind == "image") {
            CrashReport::Image image;
            const std::string_view base = take(line);
            const std::string_view size = take(line);
            image.code_id = take(line);
            image.name = line;
            if (!read(base, image.base, 16) || !read(size, image.size, 16) ||
                !has_only(image.code_id, hex_digits) || image.code_id.size() > 128 ||
                !has_only(image.name, name_letters) || image.name.size() > 255) {
                break;
            }
            report.images.push_back(std::move(image));
        } else if (kind == "frame") {
            std::uint64_t address = 0;
            if (!read(line, address, 16)) {
                break;
            }
            report.frames.push_back(address);
        }
        if (!right) {
            return std::nullopt;
        }
    }
    return right && !report.session.empty() && !report.release.empty() ? std::optional(report)
                                                                       : std::nullopt;
}

} // namespace ord
