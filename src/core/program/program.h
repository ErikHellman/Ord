// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace ord {

// What a program or a library has in it: functions and data. Ord only reads the file.
struct Program {
    enum class Kind : std::uint8_t { Function, Data, Other };
    enum class Scope : std::uint8_t { Exported, Imported, Internal };
    static constexpr std::uint64_t none = ~std::uint64_t{0};
    struct Name {
        std::uint32_t begin = 0; // in `names`
        std::uint32_t size = 0;
    };
    struct Symbol {
        Name name; // as a person writes it
        Name raw;  // as it is in the file, if that is different, or empty
        std::uint64_t address = none;
        std::uint64_t size = none;
        std::uint64_t offset = none; // in the file
        Kind kind = Kind::Other;
        Scope scope = Scope::Internal;
    };
    enum class Type : std::uint8_t { Program, Library, Object, StaticLibrary, Core, Other };

    std::string format; // "ELF"
    Type type = Type::Other;
    std::string processor;               // "x86-64"
    std::vector<std::string> processors; // if the file has code for more than one
    std::size_t chosen = 0;              // of them
    std::vector<std::string> libraries;  // that it needs
    std::vector<Symbol> symbols;
    std::string names;
    bool internal = false; // it lists what is internal
    bool more = false;     // it has more symbols than Ord shows

    std::string_view text(Name name) const {
        return std::string_view(names).substr(name.begin, name.size);
    }
};

// By its first bytes
bool is_program(std::string_view first);

// Reads at most this many bytes there. It has fewer at the end of the file.
using ReadBytes = std::function<std::string(std::uint64_t offset, std::size_t size)>;
// Nothing if the file is no program, or is damaged at its beginning, or if it was stopped.
std::optional<Program> read_program(const ReadBytes& read, std::uint64_t size, std::size_t chosen,
                                    const std::stop_token& stop = {});
std::optional<Program> read_program(const std::filesystem::path& file, std::size_t chosen,
                                    const std::stop_token& stop = {});

// Writes the names of C++ as a person does, and those of Rust that are made in the same way. A few
// bytes can stand for a name without an end, so another process does it, with limits.
void make_readable(Program& program, const std::stop_token& stop = {});

} // namespace ord
