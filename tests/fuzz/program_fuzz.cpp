// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/program/program.h"
#include "fuzz.h"

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::string_view bytes = fuzz::Input(data, size).rest();
    static_cast<void>(ord::is_program(bytes));
    const ord::ReadBytes read = [bytes](std::uint64_t at, std::size_t length) {
        fuzz::check(at <= bytes.size() && length <= bytes.size() - at);
        return std::string(bytes.substr(at, length));
    };
    const auto program = ord::read_program(read, size, size % 3);
    if (program) {
        for (const auto& symbol : program->symbols) {
            fuzz::check(!program->text(symbol.name).empty());
            fuzz::check(symbol.offset == ord::Program::none || symbol.offset < size);
        }
        fuzz::check(program->processors.empty() || program->chosen < program->processors.size());
    }
    return 0;
}
