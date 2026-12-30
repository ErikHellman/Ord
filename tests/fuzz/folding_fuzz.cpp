// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/folding.h"
#include "fuzz.h"

#include <algorithm>
#include <array>

int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    fuzz::Input input(data, size);
    constexpr std::array ids{"json", "jsonc", "yaml", "toml", "ini", "xml", "hcl"};
    const ord::Language& language = *ord::language_by_id(ids.at(input.number(ids.size() - 1)));
    const std::string_view text = input.rest();
    const auto lines = static_cast<std::size_t>(std::ranges::count(text, '\n')) + 1;
    const std::vector<ord::Fold> folds = ord::find_folds(language, text);
    std::size_t next = 0;
    for (const ord::Fold& fold : folds) {
        fuzz::check(fold.first >= next && fold.first < fold.last && fold.last <= fold.end &&
                    fold.end < lines);
        next = fold.first + 1;
    }
    ord::Folded folded;
    folded.set(folds);
    std::size_t index = 0;
    for (std::size_t line = 0; line < lines; line = folded.next(line)) {
        fuzz::check(!folded.hides(line) && folded.index_of(line) == index &&
                    folded.line_at(index) == line);
        ++index;
    }
    fuzz::check(index + folded.count() == lines);
    return 0;
}
