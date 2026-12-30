// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// A host that answers with anything
#include "core/sftp.h"
#include "core/ssh_question.h"
#include "fuzz.h"

#include <algorithm>

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    fuzz::Input input(data, size);
    const std::size_t what = input.number(7);
    std::string_view rest = input.rest();
    static_cast<void>(ord::read_ssh_question(rest, what == 0 ? "none" : ""));
    ord::Sftp sftp({.send = [](std::string_view) { return true; },
                    .receive =
                        [&rest](std::span<char> bytes) {
                            if (rest.size() < bytes.size()) {
                                return false;
                            }
                            std::ranges::copy(rest.substr(0, bytes.size()), bytes.begin());
                            rest.remove_prefix(bytes.size());
                            return true;
                        }});
    if (what != 1 && !sftp.start()) {
        return 0;
    }
    if (const auto lists = sftp.list({"/a", "/b"})) {
        for (const auto& list : *lists) {
            if (!list) {
                continue;
            }
            for (const auto& entry : *list) {
                fuzz::check(!entry.name.contains('/') && entry.name != ".." && !entry.name.empty());
            }
        }
    }
    const auto handle = sftp.open("/a", ord::Sftp::Read);
    std::size_t got = 0;
    static_cast<void>(sftp.read(handle.value_or("x"), 0, 100'000, [&](std::string_view bytes) {
        got += bytes.size();
        return true;
    }));
    fuzz::check(got <= 100'000);
    if (const auto path = sftp.real_path(".")) {
        fuzz::check(path->starts_with('/'));
    }
    static_cast<void>(sftp.stat_all({"/a", "/b", "/c"}));
    static_cast<void>(sftp.write("x", 0, "some text"));
    static_cast<void>(sftp.flush());
    return 0;
}
