// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/language.h"
#include "core/text_buffer.h"

#include <vector>

namespace ord {

// A part of a data file whose lines can hide, without its first line.
struct Fold {
    std::size_t first = 0; // stays
    std::size_t last = 0;  // the last line that hides
    // The last line of the part, which stays if it only closes it.
    std::size_t end = 0;
    bool operator==(const Fold&) const = default;
};

// JSON, YAML, TOML, INI, XML and HCL
bool can_fold(const Language& language);
bool can_fold(const Language& language, const Text& text); // also small enough
// Ordered by the first line, with at most one part for each line
std::vector<Fold> find_folds(const Language& language, std::string_view text);

// The parts of a text that are folded now.
class Folded {
public:
    struct Lines {
        std::size_t first;
        std::size_t last;
        std::size_t before; // number of hidden lines above
        bool operator==(const Lines&) const = default;
    };

    const std::vector<Fold>& folds() const { return folds_; }
    bool empty() const { return folds_.empty(); }
    void set(std::vector<Fold> folds);
    void fold(const Fold& fold);
    // Opens all parts that hide this line. False if it shows already.
    bool reveal(std::size_t line);
    // Opens the part with this first line.
    bool open(std::size_t first);
    const Fold* at(std::size_t first) const;
    // An edit replaced the lines from `line` to `old_last`. Opens the parts that it touches.
    void edited(std::size_t line, std::size_t old_last, std::ptrdiff_t added);

    // Hidden lines without overlap
    const std::vector<Lines>& hidden() const { return hidden_; }
    bool hides(std::size_t line) const { return rangeOf(line) != nullptr; }
    // The next line that shows, which can be after the last line of the text
    std::size_t next(std::size_t line) const;
    // The line before, or this one if it is the first
    std::size_t previous(std::size_t line) const;
    // The number of lines that show above this one. A hidden line has that of its fold.
    std::size_t index_of(std::size_t line) const;
    std::size_t line_at(std::size_t index) const;
    std::size_t count() const; // of hidden lines

private:
    const Lines* rangeOf(std::size_t line) const;
    void update();

    std::vector<Fold> folds_; // ascending
    std::vector<Lines> hidden_;
};

} // namespace ord
