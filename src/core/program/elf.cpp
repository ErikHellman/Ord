// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "reader.h"

#include <algorithm>
#include <array>
#include <functional>
#include <unordered_set>
#include <utility>

namespace ord::program {
namespace {

constexpr std::array<std::pair<std::uint16_t, std::string_view>, 18> machines{{
    {2, "SPARC"},
    {3, "x86"},
    {4, "68000"},
    {8, "MIPS"},
    {20, "PowerPC"},
    {21, "PowerPC 64"},
    {22, "S/390"},
    {40, "ARM"},
    {42, "SuperH"},
    {43, "SPARC 64"},
    {50, "Itanium"},
    {62, "x86-64"},
    {83, "AVR"},
    {94, "Xtensa"},
    {183, "ARM64"},
    {243, "RISC-V"},
    {247, "BPF"},
    {258, "LoongArch"},
}};

struct Section {
    std::uint32_t type = 0;
    std::uint64_t flags = 0;
    std::uint64_t address = 0;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::uint32_t link = 0;
};

constexpr std::uint32_t symbol_table = 2;
constexpr std::uint32_t dynamic_table = 6;
constexpr std::uint32_t without_bytes = 8;
constexpr std::uint32_t dynamic_symbols = 11;

class Elf {
public:
    Elf(const Part& part, Program& program, Maker& maker, bool wide, bool big)
        : part_(part), program_(program), maker_(maker), wide_(wide), big_(big) {}

    void read() {
        const Bytes head = part_.bytes(0, 64, big_);
        const std::uint16_t type = head.u16(16);
        object_ = type == 1;
        program_.type = type == 1   ? Program::Type::Object
                        : type == 2 ? Program::Type::Program
                        : type == 3 ? Program::Type::Library
                        : type == 4 ? Program::Type::Core
                                    : Program::Type::Other;
        const std::uint16_t machine = head.u16(18);
        const auto* const found = std::ranges::find(
            machines, machine, &std::pair<std::uint16_t, std::string_view>::first);
        program_.processor = found != machines.end() ? std::string(found->second)
                                                     : "processor " + std::to_string(machine);
        if (machine == 243 || machine == 8) {
            program_.processor += wide_ ? " 64" : " 32";
        }
        if (type == 3 && has_interpreter(head)) {
            program_.type = Program::Type::Program; // one that can run at any address
        }
        read_sections(head);
        for (const Section& section : sections_) {
            if (section.type == dynamic_table) {
                read_needed(section);
            }
        }
        // First what other programs see. The complete table has the same symbols again.
        for (const std::uint32_t wanted : {dynamic_symbols, symbol_table}) {
            for (const Section& section : sections_) {
                if (section.type == wanted && !read_symbols(section, wanted == symbol_table)) {
                    return;
                }
            }
        }
    }

private:
    bool has_interpreter(const Bytes& head) const {
        const std::uint64_t at = wide_ ? head.u64(32) : head.u32(28);
        const std::uint64_t each = head.u16(wide_ ? 54 : 42);
        const std::uint64_t count = head.u16(wide_ ? 56 : 44);
        const Bytes table = part_.bytes(at, each * count, big_);
        for (std::uint64_t i = 0; i < count; ++i) {
            if (table.u32(i * each) == 3) {
                return true;
            }
        }
        return false;
    }

    void read_sections(const Bytes& head) {
        const std::uint64_t at = wide_ ? head.u64(40) : head.u32(32);
        const std::uint64_t each = head.u16(wide_ ? 58 : 46);
        std::uint64_t count = head.u16(wide_ ? 60 : 48);
        const std::uint64_t least = wide_ ? 64 : 40;
        if (at == 0 || each < least) {
            return;
        }
        if (count == 0) { // too many for its field
            const Bytes first = part_.bytes(at, least, big_);
            count = first.word(wide_ ? 32 : 20, wide_);
        }
        count = std::min<std::uint64_t>(count, 1'000'000);
        const Bytes table = part_.bytes(at, each * count, big_);
        for (std::uint64_t i = 0; i < count && table.has(i * each, least); ++i) {
            const std::uint64_t base = i * each;
            sections_.push_back({.type = table.u32(base + 4),
                                 .flags = table.word(base + 8, wide_),
                                 .address = table.word(base + (wide_ ? 16 : 12), wide_),
                                 .offset = table.word(base + (wide_ ? 24 : 16), wide_),
                                 .size = table.word(base + (wide_ ? 32 : 20), wide_),
                                 .link = table.u32(base + (wide_ ? 40 : 24))});
        }
    }

    Bytes linked(const Section& section) const {
        if (section.link >= sections_.size()) {
            return {};
        }
        const Section& strings = sections_[section.link];
        return part_.bytes(strings.offset, strings.size, big_);
    }

    void read_needed(const Section& section) {
        const Bytes names = linked(section);
        const Bytes table = part_.bytes(section.offset, section.size, big_);
        const std::uint64_t each = wide_ ? 16 : 8;
        for (std::uint64_t at = 0; table.has(at, each); at += each) {
            const std::uint64_t tag = table.word(at, wide_);
            if (tag == 0) {
                return;
            }
            if (tag == 1) {
                maker_.need(names.text(table.word(at + (each / 2), wide_)));
            }
        }
    }

    bool read_symbols(const Section& section, bool complete) {
        const Bytes names = linked(section);
        const Bytes table = part_.bytes(section.offset, section.size, big_);
        const std::uint64_t each = wide_ ? 24 : 16;
        program_.internal = program_.internal || (complete && table.size() > each);
        for (std::uint64_t at = each; table.has(at, each); at += each) {
            if (at % (each * 4096) == 0 && part_.stop.stop_requested()) {
                return false;
            }
            const std::string_view name = names.text(table.u32(at));
            const std::uint8_t info = table.u8(at + (wide_ ? 4 : 12));
            const std::uint8_t other = table.u8(at + (wide_ ? 5 : 13));
            const std::uint16_t place = table.u16(at + (wide_ ? 6 : 14));
            const std::uint64_t value = table.word(at + (wide_ ? 8 : 4), wide_);
            const std::uint64_t size = table.word(at + (wide_ ? 16 : 8), wide_);
            const unsigned type = info & 15U;
            // Sections, source files, and the marks of ARM between code and data
            if (name.empty() || type == 3 || type == 4 ||
                (name.size() > 1 && name[0] == '$' &&
                 (name[1] == 'a' || name[1] == 'd' || name[1] == 't' || name[1] == 'x') &&
                 (name.size() == 2 || name[2] == '.'))) {
                continue;
            }
            const bool here = place != 0;
            if (complete && !object_) {
                if (!here || seen_.contains(mark_of(value, name))) {
                    continue;
                }
            } else if (here) {
                seen_.insert(mark_of(value, name.substr(0, name.find('@'))));
            }
            const bool is_local = info >> 4U == 0 || (other & 3U) == 1 || (other & 3U) == 2;
            Program::Symbol symbol{
                .size = size != 0 ? size : Program::none,
                .kind = type == 2 || type == 10               ? Program::Kind::Function
                        : type == 1 || type == 5 || type == 6 ? Program::Kind::Data
                                                              : kind_of(place),
                .scope = !here                                ? Program::Scope::Imported
                         : (complete && !object_) || is_local ? Program::Scope::Internal
                                                              : Program::Scope::Exported};
            if (here && place < 0xFF00) {
                symbol.address = value;
                symbol.offset = offset_of(place, value, type);
            }
            if (!maker_.add(name.substr(0, complete ? name.size() : name.find('@')), symbol)) {
                return false;
            }
        }
        return true;
    }

    static std::uint64_t mark_of(std::uint64_t address, std::string_view name) {
        return std::hash<std::string_view>{}(name) ^ (address * 0x9E3779B97F4A7C15U);
    }

    Program::Kind kind_of(std::uint16_t place) const {
        if (place == 0 || place >= sections_.size()) {
            return Program::Kind::Other;
        }
        return (sections_[place].flags & 4U) != 0 ? Program::Kind::Function : Program::Kind::Data;
    }

    std::uint64_t offset_of(std::uint16_t place, std::uint64_t value, unsigned type) const {
        if (place >= sections_.size() || type == 6) { // each thread has its own
            return Program::none;
        }
        const Section& section = sections_[place];
        if (program_.processor == "ARM" && type == 2) {
            value &= ~std::uint64_t{1}; // says only which kind of code it is
        }
        const std::uint64_t in_section = object_ ? value : value - section.address;
        return section.type == without_bytes || in_section >= section.size
                   ? Program::none
                   : part_.begin + section.offset + in_section;
    }

    const Part& part_;
    Program& program_;
    Maker& maker_;
    bool wide_;
    bool big_;
    bool object_ = false;
    std::vector<Section> sections_;
    std::unordered_set<std::uint64_t> seen_;
};

} // namespace

bool read_elf(const Part& part, Program& program, Maker& maker) {
    const Bytes head = part.bytes(0, 52, false);
    if (head.text(0, 4) != "\x7F"
                           "ELF" ||
        head.size() < 52) {
        return false;
    }
    program.format = "ELF";
    Elf(part, program, maker, head.u8(4) == 2, head.u8(5) == 2).read();
    return true;
}

} // namespace ord::program
