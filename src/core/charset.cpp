// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/charset.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <iconv.h>
#include <limits>
#include <memory>

namespace ord {
namespace {

constexpr std::string_view unknown = "\xEF\xBF\xBD";
constexpr std::string_view digits =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

class Converter {
public:
    explicit Converter(const char* charset) : handle_(iconv_open("UTF-8", charset)) {}
    ~Converter() {
        if (*this) {
            iconv_close(handle_);
        }
    }
    Converter(const Converter&) = delete;
    Converter& operator=(const Converter&) = delete;
    explicit operator bool() const {
        return reinterpret_cast<std::intptr_t>(handle_) != -1; // NOLINT(*-reinterpret-cast)
    }

    std::string convert(std::string_view bytes) {
        std::string result;
        std::string copy(bytes); // iconv wants to change the pointer, not the bytes
        char* in = copy.data();
        std::size_t left = copy.size();
        std::array<char, 4096> part{};
        while (left > 0) {
            char* out = part.data();
            std::size_t room = part.size();
            const std::size_t done = iconv(handle_, &in, &left, &out, &room);
            const int error = errno;
            result.append(part.data(), part.size() - room);
            if (done != std::numeric_limits<std::size_t>::max()) {
                break;
            }
            if (error == E2BIG) {
                continue;
            }
            result += unknown;
            if (error != EILSEQ) {
                break; // The last character is not complete.
            }
            ++in;
            --left;
        }
        return result;
    }

private:
    iconv_t handle_;
};

} // namespace

bool is_utf8(std::string_view bytes) {
    std::size_t i = 0;
    while (i < bytes.size()) {
        const auto first = static_cast<unsigned char>(bytes[i]);
        const std::size_t size = first < 0x80                    ? 1
                                 : first >= 0xC2 && first < 0xE0 ? 2
                                 : first >= 0xE0 && first < 0xF0 ? 3
                                 : first >= 0xF0 && first < 0xF5 ? 4
                                                                 : 0;
        if (size == 0 || i + size > bytes.size()) {
            return false;
        }
        for (std::size_t j = 1; j < size; ++j) {
            if ((static_cast<unsigned char>(bytes[i + j]) & 0xC0U) != 0x80) {
                return false;
            }
        }
        const auto second = size > 1 ? static_cast<unsigned char>(bytes[i + 1]) : 0x80U;
        if ((first == 0xE0 && second < 0xA0) || (first == 0xED && second > 0x9F) ||
            (first == 0xF0 && second < 0x90) || (first == 0xF4 && second > 0x8F)) {
            return false;
        }
        i += size;
    }
    return true;
}

std::string to_utf8(std::string_view bytes, std::string_view charset) {
    std::string name;
    for (const char c : charset) {
        // Only what a name has, because iconv gives a meaning to other characters.
        const bool good = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                          (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == ':';
        if (!good || name.size() > 40) {
            name.clear();
            break;
        }
        name += c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
    }
    if (name == "UTF-8" || name == "UTF8" || name == "US-ASCII" || name == "ASCII") {
        if (is_utf8(bytes)) {
            return std::string(bytes);
        }
        name = name.starts_with("UTF") ? "UTF-8" : "WINDOWS-1252";
    }
    if (name.empty() || name == "ISO-8859-1") { // what most programs mean with it
        name = "WINDOWS-1252";
    }
    Converter converter(name.c_str());
    return converter ? converter.convert(bytes) : Converter("WINDOWS-1252").convert(bytes);
}

std::string from_base64(std::string_view text) {
    static constexpr auto values = [] {
        std::array<signed char, 256> table{};
        table.fill(-1);
        for (std::size_t i = 0; i < digits.size(); ++i) {
            table.at(static_cast<unsigned char>(digits[i])) = static_cast<signed char>(i);
        }
        return table;
    }();
    std::string result;
    result.reserve(text.size() / 4 * 3);
    std::uint32_t bits = 0;
    int count = 0;
    for (const char c : text) {
        const int value = int{values.at(static_cast<unsigned char>(c))};
        if (value < 0) {
            if (c == '=') {
                bits = 0;
                count = 0;
            }
            continue;
        }
        bits = (bits << 6U) | static_cast<std::uint32_t>(value);
        count += 6;
        if (count >= 8) {
            count -= 8;
            result += static_cast<char>((bits >> static_cast<unsigned>(count)) & 0xFFU);
        }
    }
    return result;
}

std::string to_base64(std::string_view bytes) {
    std::string result;
    result.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const std::string_view part = bytes.substr(i, 3);
        std::uint32_t bits = 0;
        for (std::size_t j = 0; j < 3; ++j) {
            bits = (bits << 8U) | (j < part.size() ? static_cast<unsigned char>(part[j]) : 0U);
        }
        for (std::size_t j = 0; j < 4; ++j) {
            result += j <= part.size() ? digits[(bits >> (18U - (6U * j))) & 63U] : '=';
        }
    }
    return result;
}

} // namespace ord
