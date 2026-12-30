// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/utf16_index.h"

#include "core/utf8.h"

#include <algorithm>
#include <iterator>

namespace ord {

namespace {

constexpr std::size_t step = std::size_t{64} * 1024;

bool continues(const Text& text, std::size_t at) {
    return (static_cast<unsigned char>(text.run_at(at).front()) & 0xC0U) == 0x80U;
}

// The start of the character at `at`. Also right for bytes that are no UTF-8: a character has at
// most four bytes, so after three more of these, each one stands for itself.
std::size_t boundary(const Text& text, std::size_t at) {
    if (at >= text.size()) {
        return text.size();
    }
    for (std::size_t back = 0; back <= std::min<std::size_t>(3, at); ++back) {
        if (!continues(text, at - back)) {
            return back == 0 || at - back + utf8::decode(text.substr(at - back, 4), 0).length > at
                       ? at - back
                       : at;
        }
    }
    return at;
}

std::size_t units_in(const Text& text, std::size_t from, std::size_t to) {
    return utf8::utf16_length(text.substr(from, to - from));
}

} // namespace

void Utf16Index::update(const Text& text) {
    if (text.same_as(text_)) {
        return;
    }
    const CommonParts same = common_parts(text_, text);
    // Where a character begins depends on the bytes next to it, so these do not count as the same.
    const std::size_t kept_after = text_.size() - same.suffix + 4;
    const auto by_byte = [](const Mark& mark, std::size_t byte) { return mark.byte < byte; };
    const auto changed = std::max(marks_.begin() + 1,
                                  std::ranges::lower_bound(marks_, same.prefix, {}, &Mark::byte));
    const auto after = std::lower_bound(changed, marks_.end(), kept_after, by_byte);

    std::vector<Mark> rest(after, marks_.end());
    const std::size_t old_unit = rest.empty() ? units_ : rest.front().unit;
    for (Mark& mark : rest) {
        mark.byte = mark.byte + text.size() - text_.size();
    }
    marks_.erase(changed, marks_.end());
    text_ = text;

    const std::size_t end = rest.empty() ? text.size() : rest.front().byte;
    Mark at = marks_.back();
    while (end - at.byte > step) {
        const std::size_t next = boundary(text, at.byte + step);
        at = {.byte = next, .unit = at.unit + units_in(text, at.byte, next)};
        marks_.push_back(at);
    }
    const std::size_t new_unit = at.unit + units_in(text, at.byte, end);
    for (Mark& mark : rest) {
        mark.unit = mark.unit + new_unit - old_unit;
    }
    units_ = units_ + new_unit - old_unit;
    marks_.insert(marks_.end(), rest.begin(), rest.end());
}

std::size_t Utf16Index::unit_at(std::size_t byte) const {
    if (byte >= text_.size()) {
        return units_;
    }
    byte = boundary(text_, byte);
    const Mark& mark = *std::prev(std::ranges::upper_bound(marks_, byte, {}, &Mark::byte));
    return mark.unit + units_in(text_, mark.byte, byte);
}

std::size_t Utf16Index::byte_at(std::size_t unit) const {
    if (unit >= units_) {
        return text_.size();
    }
    const auto next = std::ranges::upper_bound(marks_, unit, {}, &Mark::unit);
    const Mark& mark = *std::prev(next);
    const std::size_t end = next == marks_.end() ? text_.size() : next->byte;
    return mark.byte +
           utf8::byte_offset(text_.substr(mark.byte, end - mark.byte), unit - mark.unit);
}

} // namespace ord
