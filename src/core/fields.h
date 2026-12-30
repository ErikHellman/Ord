// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <charconv>
#include <memory>
#include <string>
#include <string_view>

namespace ord {

// Each field has its length in front, so it can contain any bytes.
inline void put_field(std::string& out, std::string_view field) {
    out += std::to_string(field.size());
    out += ':';
    out += field;
}

class FieldReader {
public:
    explicit FieldReader(std::string_view bytes) : rest_(bytes) {}

    std::string_view field() {
        std::size_t size = 0;
        const char* begin = std::to_address(rest_.begin());
        const char* end = std::to_address(rest_.end());
        const auto [stop, error] = std::from_chars(begin, end, size);
        const auto used = static_cast<std::size_t>(stop - begin);
        if (error != std::errc() || stop == end || *stop != ':' || size > rest_.size() - used - 1) {
            valid = false;
            rest_ = {};
            return {};
        }
        const std::string_view field = rest_.substr(used + 1, size);
        rest_.remove_prefix(used + 1 + size);
        return field;
    }

    std::size_t number() {
        const std::string_view text = field();
        std::size_t value = 0;
        const auto [stop, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        valid = valid && error == std::errc() && stop == text.data() + text.size();
        return value;
    }

    bool at_end() const { return rest_.empty(); }

    bool valid = true;

private:
    std::string_view rest_;
};

} // namespace ord
