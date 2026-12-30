// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/program/program.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <set>

using namespace ord;

namespace {

std::filesystem::path sample(const char* name) {
    return std::filesystem::path(ORD_SAMPLES) / "programs" / name;
}

std::string content(const char* name) {
    std::ifstream in(sample(name), std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// "function exported shapes::area(int, int)", one in each line, sorted
std::string show(const Program& program) {
    static constexpr std::array kinds{"function", "data", "other"};
    static constexpr std::array scopes{"exported", "imported", "internal"};
    std::set<std::string> lines;
    for (const Program::Symbol& symbol : program.symbols) {
        lines.insert(std::string(kinds[static_cast<std::size_t>(symbol.kind)]) + " " +
                     scopes[static_cast<std::size_t>(symbol.scope)] + " " +
                     std::string(program.text(symbol.name)) + "\n");
    }
    std::string all;
    for (const std::string& line : lines) {
        all += line;
    }
    return all;
}

const Program::Symbol* find(const Program& program, std::string_view name) {
    const auto found = std::ranges::find_if(program.symbols, [&](const Program::Symbol& symbol) {
        return program.text(symbol.name) == name;
    });
    return found != program.symbols.end() ? &*found : nullptr;
}

using Names = std::vector<std::string>;

} // namespace

TEST(Programs, ALibraryForLinux) {
    const auto program = read_program(sample("sample.so"), 0);
    ASSERT_TRUE(program);
    EXPECT_EQ(program->format, "ELF");
    EXPECT_EQ(program->processor, "x86-64");
    EXPECT_EQ(program->type, Program::Type::Library);
    EXPECT_EQ(program->libraries, Names{"liboutside.so.1"});
    EXPECT_TRUE(program->internal);
    EXPECT_EQ(show(*program), "data exported shown_number\n"
                              "data internal _DYNAMIC\n"
                              "function exported plain_function\n"
                              "function exported shapes::area(int, int)\n"
                              "function imported from_outside\n"
                              "function internal hidden_helper(int)\n");
    const Program::Symbol* const number = find(*program, "shown_number");
    ASSERT_NE(number, nullptr);
    EXPECT_EQ(number->size, 4U);
    EXPECT_EQ(content("sample.so").substr(number->offset, 4), std::string("\x2A\0\0\0", 4));
    const Program::Symbol* const area = find(*program, "shapes::area(int, int)");
    ASSERT_NE(area, nullptr);
    EXPECT_EQ(program->text(area->raw), "_ZN6shapes4areaEii");
}

TEST(Programs, AStrippedLibraryHasNothingInternal) {
    const auto program = read_program(sample("sample-stripped.so"), 0);
    ASSERT_TRUE(program);
    EXPECT_FALSE(program->internal);
    EXPECT_EQ(program->symbols.size(), 4U);
}

TEST(Programs, AnObjectFileOfTheOtherByteOrder) {
    const auto program = read_program(sample("sample-ppc.o"), 0);
    ASSERT_TRUE(program);
    EXPECT_EQ(program->type, Program::Type::Object);
    EXPECT_EQ(program->processor, "PowerPC");
    const Program::Symbol* const number = find(*program, "shown_number");
    ASSERT_NE(number, nullptr);
    EXPECT_EQ(content("sample-ppc.o").substr(number->offset, 4), std::string("\0\0\0\x2A", 4));
    EXPECT_EQ(find(*program, "from_outside")->scope, Program::Scope::Imported);
    EXPECT_EQ(find(*program, "hidden_helper(int)")->scope, Program::Scope::Internal);
    EXPECT_EQ(find(*program, "plain_function")->scope, Program::Scope::Exported);
}

TEST(Programs, AStaticLibraryHasAllItsFiles) {
    const auto program = read_program(sample("sample.a"), 0);
    ASSERT_TRUE(program);
    EXPECT_EQ(program->type, Program::Type::StaticLibrary);
    EXPECT_EQ(program->processor, "x86-64");
    const std::string all = show(*program);
    EXPECT_TRUE(all.contains("function exported from_outside\n")) << all;
    EXPECT_TRUE(all.contains("function exported shapes::area(int, int)\n")) << all;
    const Program::Symbol* const number = find(*program, "shown_number");
    EXPECT_EQ(content("sample.a").substr(number->offset, 4), std::string("\x2A\0\0\0", 4));
}

TEST(Programs, ALibraryForWindows) {
    const auto program = read_program(sample("sample.dll"), 0);
    ASSERT_TRUE(program);
    EXPECT_EQ(program->format, "PE");
    EXPECT_EQ(program->processor, "x86-64");
    EXPECT_EQ(program->type, Program::Type::Library);
    EXPECT_EQ(program->libraries, Names{"outside.dll"});
    EXPECT_FALSE(program->internal);
    EXPECT_EQ(show(*program), "data exported shown_number\n"
                              "function exported plain_function\n"
                              "function exported shapes::area(int, int)\n"
                              "function imported from_outside\n");
    const Program::Symbol* const number = find(*program, "shown_number");
    EXPECT_EQ(content("sample.dll").substr(number->offset, 4), std::string("\x2A\0\0\0", 4));
}

TEST(Programs, AnObjectAndAnImportLibraryForWindows) {
    const auto object = read_program(sample("sample-win.obj"), 0);
    ASSERT_TRUE(object);
    EXPECT_EQ(object->format, "COFF");
    EXPECT_EQ(find(*object, "from_outside")->scope, Program::Scope::Imported);
    EXPECT_EQ(find(*object, "shapes::area(int, int)")->scope, Program::Scope::Exported);
    EXPECT_EQ(find(*object, "hidden_helper(int)")->scope, Program::Scope::Internal);
    const auto library = read_program(sample("outside.lib"), 0);
    ASSERT_TRUE(library);
    EXPECT_EQ(library->type, Program::Type::StaticLibrary);
    EXPECT_NE(find(*library, "from_outside"), nullptr);
    EXPECT_TRUE(std::ranges::contains(library->libraries, std::string("outside.dll")));
}

TEST(Programs, ALibraryForMacOnTwoProcessors) {
    const auto first = read_program(sample("sample-fat.dylib"), 0);
    ASSERT_TRUE(first);
    ASSERT_EQ(first->processors.size(), 2U);
    EXPECT_EQ(first->processor, first->processors[0]);
    const auto second = read_program(sample("sample-fat.dylib"), 1);
    ASSERT_TRUE(second);
    EXPECT_EQ(second->processor, second->processors[1]);
    EXPECT_NE(first->processor, second->processor);
    for (const auto* program : {&*first, &*second}) {
        EXPECT_EQ(program->format, "Mach-O");
        EXPECT_EQ(program->type, Program::Type::Library);
        EXPECT_TRUE(
            std::ranges::contains(program->libraries, std::string("@rpath/liboutside.dylib")));
        const std::string all = show(*program);
        EXPECT_TRUE(all.contains("function exported shapes::area(int, int)\n")) << all;
        EXPECT_TRUE(all.contains("function internal hidden_helper(int)\n")) << all;
        EXPECT_TRUE(all.contains("other imported from_outside\n")) << all;
        const Program::Symbol* const number = find(*program, "shown_number");
        ASSERT_NE(number, nullptr);
        EXPECT_EQ(content("sample-fat.dylib").substr(number->offset, 4),
                  std::string("\x2A\0\0\0", 4));
    }
}

TEST(Programs, NamesOfRust) {
    Program program;
    const auto add = [&program](std::string_view name) {
        program.symbols.push_back(
            {.name = {.begin = static_cast<std::uint32_t>(program.names.size()),
                      .size = static_cast<std::uint32_t>(name.size())}});
        program.names += name;
    };
    add("_ZN4core3fmt9Formatter3pad17h0123456789abcdefE");
    add("_ZN50_$LT$T$u20$as$u20$core..convert..From$LT$T$GT$$GT$4from17h0123456789abcdefE");
    add("_Znonsense");
    add("main");
    make_readable(program);
    EXPECT_EQ(program.text(program.symbols[0].name), "core::fmt::Formatter::pad");
    EXPECT_EQ(program.text(program.symbols[1].name), "<T as core::convert::From<T>>::from");
    EXPECT_EQ(program.text(program.symbols[2].name), "_Znonsense");
    EXPECT_EQ(program.symbols[2].raw.size, 0U);
    EXPECT_EQ(program.text(program.symbols[3].name), "main");
}

TEST(Programs, ANameThatNeverEndsStopsWithinItsLimits) {
    // Each part is twice the one before.
    std::string name = "_Z1f";
    name += "St4pairIiiE";
    for (int i = 0; i < 60; ++i) {
        name += "St4pairIS" + std::string(1, static_cast<char>('0' + (i % 10))) + "_S" +
                std::string(1, static_cast<char>('0' + (i % 10))) + "_E";
    }
    Program program;
    program.names = name + "_Z1gv";
    const auto size = static_cast<std::uint32_t>(name.size());
    program.symbols = {{.name = {.begin = 0, .size = size}}, {.name = {.begin = size, .size = 5}}};
    make_readable(program);
    EXPECT_EQ(program.symbols.size(), 2U);
}

TEST(Programs, DamagedFilesDoNoHarm) {
    for (const char* name : {"sample.so", "sample-ppc.o", "sample.a", "sample.dll",
                             "sample-win.obj", "outside.lib", "sample-fat.dylib"}) {
        const std::string whole = content(name);
        ASSERT_FALSE(whole.empty()) << name;
        for (std::size_t size = 0; size < whole.size(); size += 1 + (size / 7)) {
            const std::string part = whole.substr(0, size);
            const ReadBytes read = [&part](std::uint64_t at, std::size_t length) {
                return at < part.size() ? part.substr(at, length) : std::string();
            };
            const auto program = read_program(read, size, 0);
            EXPECT_TRUE(!program || program->symbols.size() < 100);
        }
    }
}

TEST(Programs, TheFirstBytes) {
    EXPECT_TRUE(is_program(content("sample.so")));
    EXPECT_TRUE(is_program(content("sample.dll")));
    EXPECT_TRUE(is_program(content("sample-fat.dylib")));
    EXPECT_TRUE(is_program(content("sample.a")));
    EXPECT_FALSE(is_program(std::string("\xCA\xFE\xBA\xBE\0\0\0\x34", 8))); // a class of Java
    EXPECT_FALSE(is_program("text"));
}
