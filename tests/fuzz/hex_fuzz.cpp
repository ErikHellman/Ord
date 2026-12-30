// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/hex_file.h"
#include "fuzz.h"

#include <algorithm>
#include <vector>

// Changes the bytes of a file and compares them with a simple copy of all of them.
int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    static const fuzz::Folder folder;
    fuzz::Input input(data, size);
    const std::string first(input.bytes(input.number(2000)));
    folder.write("a", first);
    auto file = ord::HexFile::open(folder.path() / "a");
    fuzz::check(file.has_value() && file->size() == first.size());

    std::string now = first;
    std::vector<std::string> states{first}; // before each step
    while (!input.empty()) {
        const std::size_t offset = input.number(first.size() + 3);
        switch (input.byte() % 5) {
        case 0:
        case 1: {
            const std::string_view bytes = input.bytes(input.byte() % 20);
            const std::string before = now;
            for (std::size_t i = 0; i < bytes.size() && offset + i < now.size(); ++i) {
                now[offset + i] = bytes[i];
            }
            file->replace(offset, bytes);
            if (now != before) {
                states.push_back(now);
            }
            break;
        }
        case 2: {
            const auto place = file->undo();
            if (place) {
                fuzz::check(*place < now.size());
                now = file->read(0, now.size());
                fuzz::check(std::ranges::contains(states, now));
            }
            break;
        }
        case 3: {
            const std::string wanted(input.bytes(1 + (input.byte() % 3)));
            const auto found = file->find({.bytes = wanted}, offset, true);
            std::size_t right = wanted.empty() ? std::string::npos : now.find(wanted, offset);
            if (right == std::string::npos && !wanted.empty()) {
                right = now.find(wanted);
            }
            fuzz::check(found.has_value() == (right != std::string::npos) &&
                        (!found || *found == right));
            break;
        }
        default:
            fuzz::check(file->read(offset, 40) ==
                        (offset < now.size() ? now.substr(offset, 40) : std::string()));
        }
        fuzz::check(file->is_modified() == (now != first));
    }
    fuzz::check(file->read(0, now.size() + 5) == now);
    const auto parsed = ord::parse_hex_bytes(ord::hex_text(now));
    fuzz::check(now.empty() || parsed == now);
    static_cast<void>(ord::parse_hex_bytes(first));
    static_cast<void>(ord::parse_offset(first));
    return 0;
}
