// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/large_text.h"
#include "fuzz.h"

#include <algorithm>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

// Compares the reader of large files with a simple list of all line starts.
int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    fuzz::Input input(data, size);
    // Many copies, so that the file has several groups
    const std::size_t copies = input.number(3) == 0 ? 1 + input.number(400) : 1;
    const std::size_t padding = input.number(3) == 0 ? 300'000 : 0; // a very long line
    const std::size_t seed = input.number(60'000);
    const std::string part(input.rest());
    std::string all(padding, 'x');
    for (std::size_t i = 0; i < copies; ++i) {
        all += part;
    }
    static const int file = ::memfd_create("fuzz", MFD_CLOEXEC);
    fuzz::check(::ftruncate(file, 0) == 0 &&
                ::pwrite(file, all.data(), all.size(), 0) == static_cast<ssize_t>(all.size()));
    const auto text = ord::LargeText::open("/proc/self/fd/" + std::to_string(file));
    fuzz::check(text.has_value() && (*text)->size() == all.size());
    (*text)->count({}, [](std::uint64_t) {});

    std::vector<std::uint64_t> starts{0};
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (all[i] == '\n') {
            starts.push_back(i + 1);
        }
    }
    fuzz::check((*text)->line_breaks() + 1 == starts.size());
    for (std::size_t i = 0; i < 40; ++i) {
        const std::size_t number = i * (seed + 1) % starts.size();
        const std::uint64_t begin = starts[number];
        const std::uint64_t end = number + 1 < starts.size() ? starts[number + 1] : all.size();
        fuzz::check((*text)->line_at(number) == begin && (*text)->number_of(begin) == number);
        fuzz::check((*text)->line_start(end > begin ? end - 1 : begin) == begin);
        const ord::LargeText::Line line = (*text)->line(begin);
        fuzz::check(line.next == (number + 1 < starts.size() ? std::optional(end) : std::nullopt));
        fuzz::check(line.text.size() <= ord::LargeText::longest_line &&
                    all.compare(begin, line.text.size(), line.text) == 0);
    }
    return 0;
}
