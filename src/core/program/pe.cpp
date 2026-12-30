// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "reader.h"

#include <algorithm>
#include <array>
#include <utility>

namespace ord::program {
namespace {

std::string processor_of(std::uint16_t machine) {
    static constexpr std::array<std::pair<std::uint16_t, std::string_view>, 8> all{{
        {0x14C, "x86"},
        {0x8664, "x86-64"},
        {0x1C0, "ARM"},
        {0x1C4, "ARM"},
        {0xAA64, "ARM64"},
        {0xA641, "ARM64EC"},
        {0x200, "Itanium"},
        {0x5064, "RISC-V 64"},
    }};
    const auto* const found =
        std::ranges::find(all, machine, &std::pair<std::uint16_t, std::string_view>::first);
    return found != all.end() ? std::string(found->second) : std::string();
}

struct Section {
    std::uint32_t address = 0;
    std::uint32_t memory = 0;
    std::uint32_t size = 0;
    std::uint32_t offset = 0;
    std::uint32_t flags = 0;
};

class Pe {
public:
    // The COFF header is at `at`.
    Pe(const Part& part, Program& program, Maker& maker, std::uint64_t at)
        : part_(part), program_(program), maker_(maker), head_(part.bytes(at, 20, false)), at_(at) {
    }

    void read_image() {
        const std::uint16_t length = head_.u16(16);
        program_.type =
            (head_.u16(18) & 0x2000U) != 0 ? Program::Type::Library : Program::Type::Program;
        const Bytes optional = part_.bytes(at_ + 20, length, false);
        wide_ = optional.u16(0) == 0x20B;
        base_ = wide_ ? optional.u64(24) : optional.u32(28);
        const std::uint32_t tables = wide_ ? 112 : 96;
        read_sections(at_ + 20 + length);
        const auto table = [&](std::uint32_t i) {
            return std::pair(optional.u32(tables + (i * 8)), optional.u32(tables + (i * 8) + 4));
        };
        read_exports(table(0).first, table(0).second);
        read_imports(table(1).first, 20, 12, 0, 16);
        read_imports(table(13).first, 32, 4, 16, 12); // those that load at the first call
        read_symbols(true);
    }

    void read_object() {
        program_.type = Program::Type::Object;
        read_sections(at_ + 20);
        read_symbols(false);
    }

private:
    void read_sections(std::uint64_t at) {
        const std::uint64_t count = head_.u16(2);
        const Bytes table = part_.bytes(at, count * 40, false);
        for (std::uint64_t i = 0; i < count && table.has(i * 40, 40); ++i) {
            const std::uint64_t base = i * 40;
            sections_.push_back({.address = table.u32(base + 12),
                                 .memory = table.u32(base + 8),
                                 .size = table.u32(base + 16),
                                 .offset = table.u32(base + 20),
                                 .flags = table.u32(base + 36)});
        }
    }

    const Section* section_at(std::uint32_t address) const {
        for (const Section& section : sections_) {
            if (address >= section.address &&
                address - section.address < std::max(section.memory, section.size)) {
                return &section;
            }
        }
        return nullptr;
    }

    std::uint64_t offset_of(std::uint32_t address) const {
        const Section* const section = section_at(address);
        return section == nullptr || address - section->address >= section->size
                   ? Program::none
                   : std::uint64_t{section->offset} + (address - section->address);
    }

    Bytes at_address(std::uint32_t address, std::uint64_t size) const {
        const std::uint64_t offset = offset_of(address);
        return offset == Program::none ? Bytes() : part_.bytes(offset, size, false);
    }

    std::string text_at(std::uint32_t address) const {
        return std::string(at_address(address, 1024).text(0));
    }

    static bool is_code(const Section* section) {
        return section != nullptr && (section->flags & 0x20000020U) != 0;
    }

    Program::Symbol symbol_at(std::uint32_t address) const {
        const std::uint64_t offset = offset_of(address);
        const Section* const section = section_at(address);
        return {.address = base_ + address,
                .offset = offset == Program::none ? offset : part_.begin + offset,
                .kind = is_code(section)     ? Program::Kind::Function
                        : section != nullptr ? Program::Kind::Data
                                             : Program::Kind::Other,
                .scope = Program::Scope::Exported};
    }

    void read_exports(std::uint32_t address, std::uint32_t size) {
        const Bytes table = at_address(address, 40);
        if (address == 0 || table.size() < 40) {
            return;
        }
        const std::uint64_t functions = std::min<std::uint64_t>(table.u32(20), most_symbols);
        const std::uint64_t count = std::min<std::uint64_t>(table.u32(24), most_symbols);
        const Bytes places = at_address(table.u32(28), functions * 4);
        const Bytes names = at_address(table.u32(32), count * 4);
        const Bytes numbers = at_address(table.u32(36), count * 2);
        for (std::uint64_t i = 0; i < count && names.has(i * 4, 4); ++i) {
            if (part_.stop.stop_requested()) {
                return;
            }
            const std::uint32_t place = places.u32(std::uint64_t{numbers.u16(i * 2)} * 4);
            Program::Symbol symbol = symbol_at(place);
            if (place >= address && place - address < size) { // another library has it
                symbol = {.kind = Program::Kind::Function, .scope = Program::Scope::Exported};
            }
            if (!maker_.add(text_at(names.u32(i * 4)), symbol)) {
                return;
            }
        }
    }

    // The places in an entry: of the name, of the names of the functions, and of the addresses
    void read_imports(std::uint32_t address, std::uint32_t each, std::uint32_t name,
                      std::uint32_t list, std::uint32_t addresses) {
        if (address == 0) {
            return;
        }
        std::size_t left = 200'000;
        for (std::uint32_t i = 0; i < 4096; ++i) {
            const Bytes entry = at_address(address + (i * each), each);
            const std::string library = text_at(entry.u32(name));
            if (entry.size() < each || library.empty() || part_.stop.stop_requested()) {
                return;
            }
            maker_.need(library);
            const std::uint32_t word = wide_ ? 8 : 4;
            const std::uint32_t begin =
                entry.u32(list) != 0 ? entry.u32(list) : entry.u32(addresses);
            for (std::uint32_t at = begin; left > 0; at += word, --left) {
                const std::uint64_t value = at_address(at, word).word(0, wide_);
                if (value == 0) {
                    break;
                }
                const bool by_number = value >> (wide_ ? 63U : 31U) != 0;
                const std::string function = by_number
                                                 ? library + " #" + std::to_string(value & 0xFFFFU)
                                                 : text_at(static_cast<std::uint32_t>(value) + 2);
                if (!function.empty() &&
                    !maker_.add(function, {.kind = Program::Kind::Function,
                                           .scope = Program::Scope::Imported})) {
                    return;
                }
            }
        }
    }

    void read_symbols(bool image) {
        const std::uint64_t at = head_.u32(8);
        const std::uint64_t count = std::min<std::uint64_t>(head_.u32(12), 4 * most_symbols);
        if (at == 0 || count == 0) {
            return;
        }
        const Bytes table = part_.bytes(at, count * 18, false);
        const std::uint64_t names_at = at + (count * 18);
        const std::uint32_t names_size = part_.bytes(names_at, 4, false).u32(0);
        const Bytes names = part_.bytes(names_at, names_size, false);
        program_.internal = true;
        for (std::uint64_t i = 0; i < count && table.has(i * 18, 18);
             i += 1 + std::uint64_t{table.u8((i * 18) + 17)}) {
            if (part_.stop.stop_requested()) {
                return;
            }
            const std::uint64_t base = i * 18;
            const std::string_view name =
                table.u32(base) == 0 ? names.text(table.u32(base + 4)) : table.text(base, 8);
            const std::uint32_t value = table.u32(base + 8);
            const std::uint16_t place = table.u16(base + 12);
            const std::uint8_t storage = table.u8(base + 16);
            const bool is_section = storage == 3 && value == 0 && table.u8(base + 17) > 0;
            if (name.empty() || (storage != 2 && storage != 3 && storage != 105) || is_section ||
                place > 0xFF00) {
                continue;
            }
            Program::Symbol symbol;
            if (place == 0) {
                if (image) {
                    continue;
                }
                symbol = {.kind = Program::Kind::Other, .scope = Program::Scope::Imported};
            } else if (place <= sections_.size()) {
                const Section& section = sections_[place - 1U];
                symbol.address = image ? base_ + section.address + value : value;
                symbol.offset =
                    value < section.size ? part_.begin + section.offset + value : Program::none;
                symbol.kind = is_code(&section) ? Program::Kind::Function : Program::Kind::Data;
                symbol.scope =
                    image || storage == 3 ? Program::Scope::Internal : Program::Scope::Exported;
            }
            if (!maker_.add(name, symbol)) {
                return;
            }
        }
    }

    const Part& part_;
    Program& program_;
    Maker& maker_;
    Bytes head_;
    std::uint64_t at_;
    bool wide_ = false;
    std::uint64_t base_ = 0;
    std::vector<Section> sections_;
};

} // namespace

bool read_pe(const Part& part, Program& program, Maker& maker) {
    const Bytes head = part.bytes(0, 64, false);
    if (head.text(0, 2) != "MZ") {
        return false;
    }
    const std::uint64_t at = head.u32(60);
    const Bytes signature = part.bytes(at, 24, false);
    if (signature.size() < 24 || signature.u32(0) != 0x4550) {
        return false;
    }
    program.format = "PE";
    const std::uint16_t machine = signature.u16(4);
    program.processor = processor_of(machine);
    if (program.processor.empty()) {
        program.processor = "processor " + std::to_string(machine);
    }
    Pe(part, program, maker, at + 4).read_image();
    return true;
}

// It has no signature, so all of its beginning must make sense.
bool read_coff(const Part& part, Program& program, Maker& maker) {
    const Bytes head = part.bytes(0, 32, false);
    if (head.u32(0) == 0xFFFF0000) { // one function of another library, in a library for a linker
        const Bytes names = part.bytes(20, head.u32(12), false);
        const std::string_view name = names.text(0);
        if (head.u16(4) != 0 || name.empty()) {
            return false;
        }
        program.processor = processor_of(head.u16(6));
        maker.need(names.text(name.size() + 1));
        maker.add(name,
                  {.kind = (head.u16(18) & 3U) == 0 ? Program::Kind::Function : Program::Kind::Data,
                   .scope = Program::Scope::Imported});
        return true;
    }
    const std::string processor = processor_of(head.u16(0));
    if (head.size() < 20 || processor.empty() || head.u16(2) == 0 || head.u16(16) != 0 ||
        head.u32(8) < 20 || head.u32(8) >= part.size ||
        std::uint64_t{head.u32(8)} + (std::uint64_t{head.u32(12)} * 18) > part.size) {
        return false;
    }
    program.format = "COFF";
    program.processor = processor;
    Pe(part, program, maker, 0).read_object();
    return true;
}

} // namespace ord::program
