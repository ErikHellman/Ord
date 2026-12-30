// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/encoding.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <string>

namespace ord {
namespace {

constexpr std::size_t sample_size = 4096;
constexpr std::size_t flush_size = std::size_t{64} * 1024;

// Windows-1252 from 0x80 to 0x9F. The five bytes without a character map to themselves,
// like in browsers, so that every byte survives.
constexpr std::array<char16_t, 32> windows_1252{
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0x008D, 0x017D, 0x008F, 0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178};

std::uint8_t byte_at(std::string_view bytes, std::size_t at) {
    return static_cast<std::uint8_t>(bytes[at]);
}

std::size_t ascii_prefix(std::string_view bytes) {
    constexpr std::size_t block = 64;
    std::size_t at = 0;
    while (bytes.size() - at >= block) {
        std::uint8_t high = 0;
        for (std::size_t i = 0; i < block; ++i) {
            high |= byte_at(bytes, at + i);
        }
        if (high >= 0x80U) {
            break;
        }
        at += block;
    }
    while (at < bytes.size() && byte_at(bytes, at) < 0x80U) {
        ++at;
    }
    return at;
}

struct Sequence {
    char32_t code_point;
    std::size_t length; // 0: not valid
};

// Reads one UTF-8 sequence. With `surrogates`, also the three-byte form of a lone surrogate.
Sequence read_utf8(std::string_view bytes, std::size_t at, bool surrogates) {
    const std::uint8_t lead = byte_at(bytes, at);
    if (lead < 0x80U) {
        return {.code_point = lead, .length = 1};
    }
    const std::size_t length = lead >= 0xF0U ? 4 : lead >= 0xE0U ? 3 : 2;
    if (lead < 0xC2U || lead > 0xF4U || bytes.size() - at < length) {
        return {.code_point = 0, .length = 0};
    }
    char32_t value = lead & (0x7FU >> length);
    for (std::size_t i = 1; i < length; ++i) {
        const std::uint8_t next = byte_at(bytes, at + i);
        if ((next & 0xC0U) != 0x80U) {
            return {.code_point = 0, .length = 0};
        }
        value = (value << 6U) | (next & 0x3FU);
    }
    const bool surrogate = value >= 0xD800U && value <= 0xDFFFU;
    if ((length == 3 && value < 0x800U) || (length == 4 && value < 0x10000U) || value > 0x10FFFFU ||
        (surrogate && !surrogates)) {
        return {.code_point = 0, .length = 0};
    }
    return {.code_point = value, .length = length};
}

bool is_utf8(std::string_view bytes) {
    std::size_t at = 0;
    while (true) {
        at += ascii_prefix(bytes.substr(at));
        if (at == bytes.size()) {
            return true;
        }
        while (at < bytes.size() && byte_at(bytes, at) >= 0x80U) {
            const Sequence sequence = read_utf8(bytes, at, false);
            if (sequence.length == 0) {
                return false;
            }
            at += sequence.length;
        }
    }
}

void append_utf8(std::string& out, char32_t code_point) {
    const auto put = [&](char32_t bits) { out.push_back(static_cast<char>(bits)); };
    if (code_point < 0x80U) {
        put(code_point);
    } else if (code_point < 0x800U) {
        put(0xC0U | (code_point >> 6U));
        put(0x80U | (code_point & 0x3FU));
    } else if (code_point < 0x10000U) {
        put(0xE0U | (code_point >> 12U));
        put(0x80U | ((code_point >> 6U) & 0x3FU));
        put(0x80U | (code_point & 0x3FU));
    } else {
        put(0xF0U | (code_point >> 18U));
        put(0x80U | ((code_point >> 12U) & 0x3FU));
        put(0x80U | ((code_point >> 6U) & 0x3FU));
        put(0x80U | (code_point & 0x3FU));
    }
}

std::size_t unit_size(Encoding encoding) {
    switch (encoding) {
    case Encoding::Utf16Le:
    case Encoding::Utf16Be:
        return 2;
    case Encoding::Utf32Le:
    case Encoding::Utf32Be:
        return 4;
    case Encoding::Utf8:
    case Encoding::Windows1252:
        break;
    }
    return 1;
}

bool big_endian(Encoding encoding) {
    return encoding == Encoding::Utf16Be || encoding == Encoding::Utf32Be;
}

char32_t read_unit(std::string_view bytes, std::size_t at, Encoding encoding) {
    const std::size_t size = unit_size(encoding);
    char32_t value = 0;
    for (std::size_t i = 0; i < size; ++i) {
        const std::size_t shift = 8 * (big_endian(encoding) ? size - 1 - i : i);
        value |= static_cast<char32_t>(byte_at(bytes, at + i)) << shift;
    }
    return value;
}

void append_unit(std::string& out, char32_t value, Encoding encoding) {
    const std::size_t size = unit_size(encoding);
    for (std::size_t i = 0; i < size; ++i) {
        const std::size_t shift = 8 * (big_endian(encoding) ? size - 1 - i : i);
        out.push_back(static_cast<char>((value >> shift) & 0xFFU));
    }
}

bool is_high(char32_t unit) {
    return unit >= 0xD800U && unit < 0xDC00U;
}
bool is_low(char32_t unit) {
    return unit >= 0xDC00U && unit < 0xE000U;
}

// Nothing if the bytes are not valid in this encoding.
std::optional<std::string> wide_to_utf8(std::string_view bytes, Encoding encoding) {
    const std::size_t size = unit_size(encoding);
    if (bytes.size() % size != 0) {
        return std::nullopt;
    }
    std::string out;
    out.reserve(bytes.size() / size * 5 / 4);
    for (std::size_t at = 0; at < bytes.size(); at += size) {
        char32_t value = read_unit(bytes, at, encoding);
        if (size == 2 && is_high(value) && bytes.size() - at >= 4) {
            if (const char32_t low = read_unit(bytes, at + 2, encoding); is_low(low)) {
                value = 0x10000U + ((value - 0xD800U) << 10U) + (low - 0xDC00U);
                at += 2;
            }
        }
        if (value > 0x10FFFFU) {
            return std::nullopt;
        }
        // Two lone surrogates of UTF-32 would come back as one character.
        if (size == 4 && value >= 0xD800U && value <= 0xDFFFU) {
            return std::nullopt;
        }
        append_utf8(out, value);
    }
    return out;
}

std::string windows_1252_to_utf8(std::string_view bytes) {
    std::string out;
    out.reserve(bytes.size() + (bytes.size() / 8));
    for (std::size_t at = 0; at < bytes.size(); ++at) {
        const std::uint8_t byte = byte_at(bytes, at);
        append_utf8(out, byte >= 0x80U && byte < 0xA0U ? windows_1252.at(byte - 0x80U) : byte);
    }
    return out;
}

std::optional<char> to_windows_1252(char32_t code_point) {
    if (code_point < 0x80U || (code_point >= 0xA0U && code_point <= 0xFFU)) {
        return static_cast<char>(code_point);
    }
    const auto* const found = std::ranges::find(windows_1252, code_point);
    if (found == windows_1252.end()) {
        return std::nullopt;
    }
    return static_cast<char>(0x80 + (found - windows_1252.begin()));
}

struct Mark {
    std::string_view bytes;
    Encoding encoding;
};
using namespace std::string_view_literals;
// UTF-32 first, because its mark starts with the one of UTF-16.
constexpr std::array marks{
    Mark{"\xFF\xFE\0\0"sv, Encoding::Utf32Le}, Mark{"\0\0\xFE\xFF"sv, Encoding::Utf32Be},
    Mark{"\xEF\xBB\xBF"sv, Encoding::Utf8}, Mark{"\xFF\xFE"sv, Encoding::Utf16Le},
    Mark{"\xFE\xFF"sv, Encoding::Utf16Be}};

// UTF-16 or UTF-32 without a mark: western text has zero bytes at fixed places.
std::optional<Encoding> guess_wide(std::string_view bytes) {
    const std::string_view sample = bytes.substr(0, sample_size);
    std::array<std::size_t, 4> zeros{};
    for (std::size_t i = 0; i < sample.size(); ++i) {
        zeros.at(i % 4) += sample[i] == '\0' ? 1U : 0U;
    }
    const std::size_t quads = sample.size() / 4;
    if (quads == 0) {
        if (sample.size() == 2 && zeros[0] + zeros[1] == 1) {
            return zeros[1] == 1 ? Encoding::Utf16Le : Encoding::Utf16Be;
        }
        return std::nullopt;
    }
    const auto most = [&](std::size_t place) { return zeros.at(place) * 10 >= quads * 9; };
    const auto few = [&](std::size_t place) { return zeros.at(place) * 10 <= quads; };
    if (bytes.size() % 4 == 0) {
        if (few(0) && most(2) && most(3)) {
            return Encoding::Utf32Le;
        }
        if (few(3) && most(0) && most(1)) {
            return Encoding::Utf32Be;
        }
    }
    const auto half = [&](std::size_t place) { return zeros.at(place) * 2 >= quads; };
    if (bytes.size() % 2 == 0) {
        if (few(0) && few(2) && half(1) && half(3)) {
            return Encoding::Utf16Le;
        }
        if (few(1) && few(3) && half(0) && half(2)) {
            return Encoding::Utf16Be;
        }
    }
    return std::nullopt;
}

// The line ending that all line breaks of the text have, or Lf.
LineEnding find_line_ending(std::string_view text) {
    std::size_t at = text.find('\r');
    if (at == std::string_view::npos || text.substr(0, at).contains('\n')) {
        return LineEnding::Lf;
    }
    const bool crlf = at + 1 < text.size() && text[at + 1] == '\n';
    if (!crlf) {
        return text.substr(at).contains('\n') ? LineEnding::Lf : LineEnding::Cr;
    }
    while (at != std::string_view::npos) {
        if (at + 1 == text.size() || text[at + 1] != '\n') {
            return LineEnding::Lf; // a lone '\r'
        }
        const std::size_t next = text.find('\r', at + 2);
        if (text.substr(at + 2, next == std::string_view::npos ? next : next - at - 2)
                .contains('\n')) {
            return LineEnding::Lf; // a lone '\n'
        }
        at = next;
    }
    return LineEnding::CrLf;
}

Text own(std::string content) {
    const auto holder = std::make_shared<const std::string>(std::move(content));
    return Text::adopt(std::shared_ptr<const char>(holder, holder->data()), holder->size());
}

std::string without_carriage_returns(std::string_view text, LineEnding ending) {
    std::string out(text);
    if (ending == LineEnding::Cr) {
        std::ranges::replace(out, '\r', '\n');
    } else {
        std::erase(out, '\r');
    }
    return out;
}

} // namespace

DecodedText decode_text(const std::shared_ptr<const char>& data, std::size_t size) {
    const std::string_view all(data.get(), size);
    DecodedText result;
    std::optional<std::string> converted;

    for (const Mark& mark : marks) {
        if (!all.starts_with(mark.bytes)) {
            continue;
        }
        const std::string_view rest = all.substr(mark.bytes.size());
        if (mark.encoding == Encoding::Utf8) {
            if (!is_utf8(rest)) {
                continue;
            }
        } else {
            converted = wide_to_utf8(rest, mark.encoding);
            if (!converted) {
                continue;
            }
        }
        result.format = {.encoding = mark.encoding, .bom = true};
        break;
    }
    // Some programs end an RTF text with a zero byte.
    const bool is_rtf = all.starts_with("{\\rtf") && all.find('\0') == size - 1;
    const bool has_zero = !result.format.bom && !is_rtf && all.contains('\0');
    if (has_zero) {
        if (const auto wide = guess_wide(all)) {
            converted = wide_to_utf8(all, *wide);
            if (converted) {
                result.format.encoding = *wide;
            }
        }
        result.binary = !converted;
    }
    if (!converted && !result.format.bom && !is_utf8(all)) {
        result.format.encoding = Encoding::Windows1252;
        converted = windows_1252_to_utf8(all);
    }

    const std::size_t skip =
        result.format.bom && result.format.encoding == Encoding::Utf8 ? marks[2].bytes.size() : 0;
    const std::string_view text = converted ? std::string_view(*converted) : all.substr(skip);
    result.format.line_ending = find_line_ending(text);
    if (result.format.line_ending != LineEnding::Lf) {
        result.text = own(without_carriage_returns(text, result.format.line_ending));
    } else if (converted) {
        result.text = own(*std::move(converted));
    } else {
        result.text =
            Text::adopt(std::shared_ptr<const char>(data, data.get() + skip), size - skip);
    }
    return result;
}

std::expected<void, Unencodable> encode_text(const Text& text, TextFormat format,
                                             const std::function<bool(std::string_view)>& sink) {
    if (format.bom) {
        const auto* const mark = std::ranges::find(marks, format.encoding, &Mark::encoding);
        if (mark != marks.end() && !sink(mark->bytes)) {
            return {};
        }
    }
    const std::string_view line_break = format.line_ending == LineEnding::CrLf ? "\r\n"
                                        : format.line_ending == LineEnding::Cr ? "\r"
                                                                               : "\n";
    std::string out;
    std::string carry; // a character that is split between two runs
    std::size_t offset = 0;
    while (offset < text.size()) {
        std::string_view run = text.run_at(offset);
        if (format.encoding == Encoding::Utf8) {
            if (format.line_ending == LineEnding::Lf) {
                if (!sink(run)) {
                    return {};
                }
            } else {
                out.clear();
                for (std::size_t at = 0; at < run.size();) {
                    const std::size_t end = std::min(run.find('\n', at), run.size());
                    out.append(run.substr(at, end - at));
                    if (end < run.size()) {
                        out.append(line_break);
                    }
                    at = end + 1;
                }
                if (!sink(out)) {
                    return {};
                }
            }
            offset += run.size();
            continue;
        }

        if (run.size() < 4 && offset + run.size() < text.size()) {
            carry = text.substr(offset, 4);
            run = carry;
        }
        std::size_t at = 0;
        while (at < run.size()) {
            const Sequence sequence = read_utf8(run, at, true);
            if (sequence.length == 0) {
                if (at > 0 && run.size() - at < 4 && offset + run.size() < text.size()) {
                    break; // goes on in the next run
                }
                return std::unexpected(Unencodable{.offset = offset + at});
            }
            char32_t value = sequence.code_point;
            if (value == '\n') {
                for (const char c : line_break) {
                    append_unit(out, static_cast<char32_t>(c), format.encoding);
                }
            } else if (format.encoding == Encoding::Windows1252) {
                const auto byte = to_windows_1252(value);
                if (!byte) {
                    return std::unexpected(Unencodable{.offset = offset + at});
                }
                out.push_back(*byte);
            } else {
                if (unit_size(format.encoding) == 2 && value >= 0x10000U) {
                    append_unit(out, 0xD800U + ((value - 0x10000U) >> 10U), format.encoding);
                    value = 0xDC00U + ((value - 0x10000U) & 0x3FFU);
                }
                append_unit(out, value, format.encoding);
            }
            at += sequence.length;
        }
        offset += at;
        if (out.size() >= flush_size) {
            if (!sink(out)) {
                return {};
            }
            out.clear();
        }
    }
    if (format.encoding != Encoding::Utf8 && !out.empty()) {
        sink(out);
    }
    return {};
}

Text with_plain_line_breaks(const Text& text) {
    std::string out;
    const std::string all = text.str();
    out.reserve(all.size());
    for (std::size_t at = 0; at < all.size(); ++at) {
        if (all[at] != '\r') {
            out.push_back(all[at]);
        } else {
            out.push_back('\n');
            at += at + 1 < all.size() && all[at + 1] == '\n' ? 1U : 0U;
        }
    }
    return own(std::move(out));
}

} // namespace ord
