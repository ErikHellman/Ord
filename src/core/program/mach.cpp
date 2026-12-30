// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "reader.h"

namespace ord::program {
namespace {

struct Section {
    std::uint64_t address = 0;
    std::uint64_t size = 0;
    std::uint32_t offset = 0;
    std::uint32_t flags = 0;
};

Program::Type type_of(std::uint32_t type) {
    switch (type) {
    case 1:
        return Program::Type::Object;
    case 2:
    case 5:
        return Program::Type::Program;
    case 4:
        return Program::Type::Core;
    case 3:
    case 6:
    case 8:
    case 9:
        return Program::Type::Library;
    default:
        return Program::Type::Other;
    }
}

} // namespace

std::string mach_processor(std::uint32_t type, std::uint32_t kind) {
    switch (type) {
    case 7:
        return "x86";
    case 0x01000007:
        return "x86-64";
    case 12:
        return "ARM";
    case 0x0100000C:
        return (kind & 0xFFFFFFU) == 2 ? "ARM64e" : "ARM64";
    case 0x0200000C:
        return "ARM64_32";
    case 18:
        return "PowerPC";
    case 0x01000012:
        return "PowerPC 64";
    default:
        return "processor " + std::to_string(type);
    }
}

bool read_mach(const Part& part, Program& program, Maker& maker) {
    const std::uint32_t magic = part.bytes(0, 4, false).u32(0);
    const bool big = magic == 0xCEFAEDFE || magic == 0xCFFAEDFE;
    const bool wide = magic == 0xFEEDFACF || magic == 0xCFFAEDFE;
    if (!big && !wide && magic != 0xFEEDFACE) {
        return false;
    }
    const Bytes head = part.bytes(0, 32, big);
    program.format = "Mach-O";
    program.type = type_of(head.u32(12));
    program.processor = mach_processor(head.u32(4), head.u32(8));
    const Bytes commands = part.bytes(wide ? 32 : 28, head.u32(20), big);
    const std::uint32_t count = head.u32(16);
    std::vector<Section> sections;
    std::uint64_t table_at = 0;
    std::uint64_t table_count = 0;
    std::uint64_t names_at = 0;
    std::uint64_t names_size = 0;
    std::uint64_t at = 0;
    for (std::uint32_t i = 0; i < count && commands.has(at, 8); ++i) {
        const std::uint32_t command = commands.u32(at) & 0x7FFFFFFFU;
        const std::uint32_t size = commands.u32(at + 4);
        if (size < 8) {
            break;
        }
        if (command == 1 || command == 0x19) { // a segment
            const bool large = command == 0x19;
            const std::uint64_t first = at + (large ? 72 : 56);
            const std::uint64_t each = large ? 80 : 68;
            const std::uint32_t inside = commands.u32(at + (large ? 64 : 48));
            for (std::uint32_t j = 0; j < inside && commands.has(first + (j * each), each); ++j) {
                const std::uint64_t base = first + (j * each);
                sections.push_back({.address = commands.word(base + 32, large),
                                    .size = commands.word(base + (large ? 40 : 36), large),
                                    .offset = commands.u32(base + (large ? 48 : 40)),
                                    .flags = commands.u32(base + (large ? 64 : 56))});
            }
        } else if (command == 2) {
            table_at = commands.u32(at + 8);
            table_count = commands.u32(at + 12);
            names_at = commands.u32(at + 16);
            names_size = commands.u32(at + 20);
        } else if (command == 0x0C || command == 0x18 || command == 0x1F || command == 0x20 ||
                   command == 0x23) {
            const std::uint32_t name = commands.u32(at + 8);
            if (name < size) {
                maker.need(commands.text(at + name, size - name));
            }
        }
        at += size;
    }
    const std::uint64_t each = wide ? 16 : 12;
    const Bytes table = part.bytes(table_at, table_count * each, big);
    const Bytes names = part.bytes(names_at, names_size, big);
    for (std::uint64_t i = 0; i < table_count && table.has(i * each, each); ++i) {
        if (i % 4096 == 0 && part.stop.stop_requested()) {
            break;
        }
        const std::uint64_t base = i * each;
        std::string_view name = names.text(table.u32(base));
        const std::uint8_t type = table.u8(base + 4);
        const std::uint8_t place = table.u8(base + 5);
        if (name.empty() || (type & 0xE0U) != 0) { // only for a debugger
            continue;
        }
        if (name.starts_with('_')) { // all names of C have it
            name.remove_prefix(1);
        }
        const std::uint64_t value = table.word(base + 8, wide);
        Program::Symbol symbol;
        if ((type & 0x0EU) == 0) {
            symbol.scope = Program::Scope::Imported;
        } else {
            const bool seen = (type & 1U) != 0 && (type & 0x10U) == 0;
            symbol.scope = seen ? Program::Scope::Exported : Program::Scope::Internal;
            program.internal = program.internal || !seen;
            symbol.address = value;
            if ((type & 0x0EU) == 0x0E && place > 0 && place <= sections.size()) {
                const Section& section = sections[place - 1U];
                symbol.kind = (section.flags & 0x80000400U) != 0 ? Program::Kind::Function
                                                                 : Program::Kind::Data;
                const std::uint64_t in_section = value - section.address;
                if (in_section < section.size && section.offset != 0) {
                    symbol.offset = part.begin + section.offset + in_section;
                }
            }
        }
        if (!maker.add(name, symbol)) {
            break;
        }
    }
    return true;
}

} // namespace ord::program
