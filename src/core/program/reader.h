// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "program.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstring>

namespace ord::program {

constexpr std::size_t most_symbols = 2'000'000;
constexpr std::size_t largest_table = std::size_t{512} * 1024 * 1024;
constexpr std::size_t longest_name = 65'536;

// Numbers in bytes that nobody can trust. What is outside is 0.
class Bytes {
public:
    Bytes() = default;
    Bytes(std::string data, bool big) : data_(std::move(data)), big_(big) {}

    std::size_t size() const { return data_.size(); }
    bool has(std::uint64_t at, std::uint64_t size) const {
        return at <= data_.size() && size <= data_.size() - at;
    }
    std::uint8_t u8(std::uint64_t at) const { return number<std::uint8_t>(at); }
    std::uint16_t u16(std::uint64_t at) const { return number<std::uint16_t>(at); }
    std::uint32_t u32(std::uint64_t at) const { return number<std::uint32_t>(at); }
    std::uint64_t u64(std::uint64_t at) const { return number<std::uint64_t>(at); }
    // An address of a program with 32 or 64 bits
    std::uint64_t word(std::uint64_t at, bool wide) const { return wide ? u64(at) : u32(at); }
    // Up to a zero
    std::string_view text(std::uint64_t at, std::size_t most = longest_name) const {
        if (at >= data_.size()) {
            return {};
        }
        const std::string_view rest = std::string_view(data_).substr(at, most);
        return rest.substr(0, rest.find('\0'));
    }

private:
    template <typename Number>
    Number number(std::uint64_t at) const {
        Number result = 0;
        if (has(at, sizeof(Number))) {
            std::memcpy(&result, data_.data() + at, sizeof(Number));
            if constexpr (sizeof(Number) > 1) {
                if (big_ != (std::endian::native == std::endian::big)) {
                    result = std::byteswap(result);
                }
            }
        }
        return result;
    }

    std::string data_;
    bool big_ = false;
};

// One program in a file. A library or a file for several processors has more than one.
struct Part {
    const ReadBytes& read;
    std::uint64_t begin;
    std::uint64_t size;
    const std::stop_token& stop;

    Bytes bytes(std::uint64_t at, std::uint64_t length, bool big) const {
        if (at >= size) {
            return {{}, big};
        }
        length = std::min({length, size - at, std::uint64_t{largest_table}});
        return {read(begin + at, static_cast<std::size_t>(length)), big};
    }
};

// Collects the symbols, with readable names.
class Maker {
public:
    Maker(Program& program, std::uint64_t file_size) : program_(program), file_size_(file_size) {}

    // False if there is no place for more
    bool add(std::string_view name, Program::Symbol symbol);
    void need(std::string_view library);

private:
    Program& program_;
    std::uint64_t file_size_;
};

// Each one adds to `program`, and is false if the bytes are not of its format.
bool read_elf(const Part& part, Program& program, Maker& maker);
bool read_pe(const Part& part, Program& program, Maker& maker);
bool read_coff(const Part& part, Program& program, Maker& maker);
bool read_mach(const Part& part, Program& program, Maker& maker);
std::string mach_processor(std::uint32_t type, std::uint32_t kind);

} // namespace ord::program
