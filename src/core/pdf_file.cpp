// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/pdf_file.h"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <limits>
#include <ranges>

namespace ord {
namespace {

constexpr std::size_t worth_packing = 1024;

constexpr int most_depth = 60;
constexpr std::uint32_t most_objects = 20'000'000;
constexpr std::size_t most_pages = 100'000;
constexpr std::size_t most_unpacked = std::size_t{128} * 1024 * 1024;

const PdfValue nothing;

bool is_space(char c) {
    return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\0';
}

bool is_delimiter(char c) {
    return std::string_view("()<>[]{}/%").contains(c);
}

int hex_digit(char c) {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

void skip_space(std::string_view text, std::size_t& at) {
    while (at < text.size()) {
        if (text[at] == '%') {
            while (at < text.size() && text[at] != '\n' && text[at] != '\r') {
                ++at;
            }
        } else if (is_space(text[at])) {
            ++at;
        } else {
            return;
        }
    }
}

bool take(std::string_view text, std::size_t& at, std::string_view word) {
    skip_space(text, at);
    if (!text.substr(std::min(at, text.size())).starts_with(word)) {
        return false;
    }
    at += word.size();
    return true;
}

std::optional<std::uint64_t> take_number(std::string_view text, std::size_t& at) {
    skip_space(text, at);
    std::uint64_t value = 0;
    const char* const end = text.data() + text.size();
    const auto [next, error] = std::from_chars(text.data() + std::min(at, text.size()), end, value);
    if (error != std::errc()) {
        return std::nullopt;
    }
    at = static_cast<std::size_t>(next - text.data());
    return value;
}

std::string read_string(std::string_view text, std::size_t& at) {
    std::string value;
    int depth = 1;
    ++at;
    while (at < text.size()) {
        char c = text[at++];
        if (c == '(') {
            ++depth;
        } else if (c == ')') {
            if (--depth == 0) {
                break;
            }
        } else if (c == '\r') { // a line break counts as one character
            at += at < text.size() && text[at] == '\n' ? 1U : 0U;
            c = '\n';
        } else if (c == '\\' && at < text.size()) {
            c = text[at++];
            constexpr std::string_view from = "nrtbf";
            constexpr std::string_view to = "\n\r\t\b\f";
            if (const auto known = from.find(c); known != std::string_view::npos) {
                c = to[known];
            } else if (c >= '0' && c <= '7') {
                int code = c - '0';
                for (int i = 0; i < 2 && at < text.size() && text[at] >= '0' && text[at] <= '7';
                     ++i) {
                    code = (code * 8) + text[at++] - '0';
                }
                c = static_cast<char>(code);
            } else if (c == '\n' || c == '\r') {
                at += c == '\r' && at < text.size() && text[at] == '\n' ? 1U : 0U;
                continue;
            }
        }
        value += c;
    }
    return value;
}

std::string read_hex(std::string_view text, std::size_t& at) {
    std::string value;
    int high = -1;
    ++at;
    while (at < text.size() && text[at] != '>') {
        const int digit = hex_digit(text[at++]);
        if (digit >= 0) {
            if (high < 0) {
                high = digit;
            } else {
                value += static_cast<char>((high * 16) + digit);
                high = -1;
            }
        }
    }
    ++at;
    if (high >= 0) {
        value += static_cast<char>(high * 16);
    }
    return value;
}

std::string read_name(std::string_view text, std::size_t& at) {
    std::string value;
    ++at;
    while (at < text.size() && !is_space(text[at]) && !is_delimiter(text[at])) {
        if (text[at] == '#' && at + 2 < text.size() && hex_digit(text[at + 1]) >= 0 &&
            hex_digit(text[at + 2]) >= 0) {
            value += static_cast<char>((hex_digit(text[at + 1]) * 16) + hex_digit(text[at + 2]));
            at += 3;
        } else {
            value += text[at++];
        }
    }
    return value;
}

std::optional<PdfValue> read_value(std::string_view text, std::size_t& at, int depth);

// A number, or a reference such as "12 0 R"
std::optional<PdfValue> read_number(std::string_view text, std::size_t& at) {
    std::size_t end = at;
    while (end < text.size() && (std::string_view("+-.").contains(text[end]) ||
                                 (text[end] >= '0' && text[end] <= '9'))) {
        ++end;
    }
    std::string_view word = text.substr(at, end - at);
    if (word.starts_with('+')) {
        word.remove_prefix(1);
    }
    std::int64_t whole = 0;
    const char* const first = word.data(); // NOLINT(bugprone-suspicious-stringview-data-usage)
    const char* const last = first + word.size();
    if (const auto [next, error] = std::from_chars(first, last, whole);
        error == std::errc() && next == last) {
        at = end;
        if (whole > 0 && std::cmp_less_equal(whole, most_objects)) {
            std::size_t after = end;
            if (after < text.size() && is_space(text[after])) {
                const auto generation = take_number(text, after);
                if (generation && *generation <= 65'535 && after < text.size() &&
                    is_space(text[after]) && take(text, after, "R") &&
                    (after == text.size() || is_space(text[after]) || is_delimiter(text[after]))) {
                    at = after;
                    return PdfValue::Ref{.number = static_cast<std::uint32_t>(whole),
                                         .generation = static_cast<std::uint32_t>(*generation)};
                }
            }
        }
        return whole;
    }
    double value = 0;
    if (std::from_chars(first, last, value, std::chars_format::fixed).ec != std::errc() ||
        !std::isfinite(value)) {
        return std::nullopt;
    }
    at = end;
    return value;
}

std::optional<PdfValue> read_dict(std::string_view text, std::size_t& at, int depth) {
    PdfValue::Dict dict;
    at += 2;
    while (true) {
        if (take(text, at, ">>")) {
            return dict;
        }
        if (at >= text.size() || text[at] != '/') {
            return std::nullopt;
        }
        std::string key = read_name(text, at);
        auto value = read_value(text, at, depth + 1);
        if (!value) {
            return std::nullopt;
        }
        dict.emplace_back(std::move(key), std::move(*value));
    }
}

std::optional<PdfValue> read_value(std::string_view text, std::size_t& at, int depth) {
    skip_space(text, at);
    if (at >= text.size() || depth > most_depth) {
        return std::nullopt;
    }
    const char c = text[at];
    if (c == '/') {
        return PdfValue::Name{read_name(text, at)};
    }
    if (c == '(') {
        return read_string(text, at);
    }
    if (c == '<') {
        return text.substr(at).starts_with("<<") ? read_dict(text, at, depth)
                                                 : PdfValue(read_hex(text, at));
    }
    if (c == '[') {
        PdfValue::Array array;
        ++at;
        while (!take(text, at, "]")) {
            auto value = read_value(text, at, depth + 1);
            if (!value) {
                return std::nullopt;
            }
            array.push_back(std::move(*value));
        }
        return array;
    }
    for (const auto& [word, value] :
         {std::pair("true", PdfValue(true)), std::pair("false", PdfValue(false)),
          std::pair("null", PdfValue())}) {
        if (text.substr(at).starts_with(word)) {
            at += std::string_view(word).size();
            return value;
        }
    }
    return read_number(text, at);
}

std::string deflated(const std::string& open) {
    uLongf size = compressBound(open.size());
    std::string packed(size, '\0');
    const int code = compress(reinterpret_cast<Bytef*>(packed.data()), &size,
                              reinterpret_cast<const Bytef*>(open.data()), open.size());
    packed.resize(code == Z_OK ? size : 0);
    return packed;
}

std::optional<std::string> inflated(std::string_view packed) {
    std::string result;
    z_stream state{};
    if (inflateInit(&state) != Z_OK) {
        return std::nullopt;
    }
    // zlib does not write there.
    state.next_in = const_cast<Bytef*>( // NOLINT(cppcoreguidelines-pro-type-const-cast)
        reinterpret_cast<const Bytef*>(packed.data()));
    state.avail_in = static_cast<uInt>(packed.size());
    std::array<char, 65'536> block{};
    int code = Z_OK;
    while (code == Z_OK && result.size() <= most_unpacked) {
        state.next_out = reinterpret_cast<Bytef*>(block.data());
        state.avail_out = static_cast<uInt>(block.size());
        code = inflate(&state, Z_NO_FLUSH);
        result.append(block.data(), block.size() - state.avail_out);
    }
    inflateEnd(&state);
    // Many files have no right end, but all of their data.
    return result.size() <= most_unpacked && (code == Z_STREAM_END || !result.empty())
               ? std::optional(std::move(result))
               : std::nullopt;
}

// The filters of PNG, which PDFs use for tables
std::optional<std::string> unfiltered(const std::string& data, std::size_t columns,
                                      std::size_t bytes_each) {
    if (columns == 0 || columns > 1'000'000) {
        return std::nullopt;
    }
    std::string result;
    std::string row(columns, '\0');
    for (std::size_t at = 0; at + columns < data.size(); at += columns + 1) {
        const char kind = data[at];
        std::string next = data.substr(at + 1, columns);
        for (std::size_t i = 0; i < columns; ++i) {
            const auto byte = [](const std::string& from, std::size_t place) {
                return static_cast<int>(static_cast<unsigned char>(from[place]));
            };
            const int left = i >= bytes_each ? byte(next, i - bytes_each) : 0;
            const int up = byte(row, i);
            const int corner = i >= bytes_each ? byte(row, i - bytes_each) : 0;
            int add = 0;
            if (kind == 1) {
                add = left;
            } else if (kind == 2) {
                add = up;
            } else if (kind == 3) {
                add = (left + up) / 2;
            } else if (kind == 4) {
                const int guess = left + up - corner;
                const int to_left = std::abs(guess - left);
                const int to_up = std::abs(guess - up);
                const int to_corner = std::abs(guess - corner);
                add = to_left <= to_up && to_left <= to_corner ? left
                      : to_up <= to_corner                     ? up
                                                               : corner;
            }
            next[i] = static_cast<char>(byte(next, i) + add);
        }
        result += next;
        row = std::move(next);
    }
    return result;
}

} // namespace

std::optional<PdfValue> read_pdf_value(std::string_view text, std::size_t& at) {
    return read_value(text, at, 0);
}

// ---------------------------------------------------------------- values

std::optional<double> PdfValue::number() const {
    if (const auto* whole = std::get_if<std::int64_t>(&value_)) {
        return static_cast<double>(*whole);
    }
    const auto* real = std::get_if<double>(&value_);
    return real != nullptr ? std::optional(*real) : std::nullopt;
}

std::optional<std::int64_t> PdfValue::integer() const {
    const auto* whole = std::get_if<std::int64_t>(&value_);
    return whole != nullptr ? std::optional(*whole) : std::nullopt;
}

const PdfValue& PdfValue::operator[](std::string_view key) const {
    if (const Dict* all = dict()) {
        const auto found = std::ranges::find(*all, key, &Entry::first);
        if (found != all->end()) {
            return found->second;
        }
    }
    return nothing;
}

void PdfValue::set(std::string_view key, PdfValue value) {
    if (dict() == nullptr) {
        value_ = Dict();
    }
    Dict& all = std::get<Dict>(value_);
    const auto found = std::ranges::find(all, key, &Entry::first);
    if (value.empty()) {
        if (found != all.end()) {
            all.erase(found);
        }
    } else if (found != all.end()) {
        found->second = std::move(value);
    } else {
        all.emplace_back(std::string(key), std::move(value));
    }
}

void PdfValue::write(std::string& to) const {
    if (empty()) {
        to += "null";
    } else if (const auto* yes = std::get_if<bool>(&value_)) {
        to += *yes ? "true" : "false";
    } else if (const auto* whole = std::get_if<std::int64_t>(&value_)) {
        to += std::to_string(*whole);
    } else if (const auto* real = std::get_if<double>(&value_)) {
        std::array<char, 400> digits{}; // enough for each number without an exponent
        const auto end = std::to_chars(digits.data(), digits.data() + digits.size(), *real,
                                       std::chars_format::fixed);
        to.append(digits.data(), end.ptr);
    } else if (const Name* word = name()) {
        to += '/';
        for (const char c : word->name) {
            if (c <= ' ' || c > '~' || c == '#' || is_delimiter(c)) {
                to += std::format("#{:02X}", static_cast<unsigned char>(c));
            } else {
                to += c;
            }
        }
    } else if (const Ref* other = ref()) {
        to += std::format("{} {} R", other->number, other->generation);
    } else if (const std::string* text = string()) {
        to += '(';
        for (const char c : *text) {
            if (c == '\r') {
                to += "\\r";
                continue;
            }
            if (c == '(' || c == ')' || c == '\\') {
                to += '\\';
            }
            to += c;
        }
        to += ')';
    } else if (const Array* list = array()) {
        to += '[';
        for (const PdfValue& each : *list) {
            if (&each != &list->front()) {
                to += ' ';
            }
            each.write(to);
        }
        to += ']';
    } else {
        to += "<<";
        for (const auto& [key, value] : *dict()) {
            PdfValue(Name{key}).write(to);
            to += ' ';
            value.write(to);
        }
        to += ">>";
    }
}

// ---------------------------------------------------------------- reading

std::expected<PdfFile, PdfFile::Error> PdfFile::open(std::shared_ptr<const std::string> bytes) {
    PdfFile file;
    file.bytes_ = std::move(bytes);
    const std::string_view all = *file.bytes_;
    const std::size_t header = all.substr(0, 1024).find("%PDF-");
    file.header_ = header == std::string_view::npos ? 0 : header;
    if (!file.read_places()) {
        return std::unexpected(Error::Damaged);
    }
    if (!file.trailer_["Encrypt"].empty()) {
        return std::unexpected(Error::Encrypted);
    }
    file.read_pages();
    if (file.pages_.empty()) {
        return std::unexpected(Error::Damaged);
    }
    return file;
}

bool PdfFile::read_places() {
    const std::string_view all = *bytes_;
    const std::size_t found = all.rfind("startxref");
    if (found == std::string_view::npos) {
        return false;
    }
    std::size_t at = found + 9;
    auto next = take_number(all, at);
    std::set<std::uint64_t> seen;
    while (next) {
        if (!seen.insert(*next).second) {
            return false;
        }
        std::size_t place = header_ + *next;
        if (*next >= all.size() || place >= all.size()) {
            return false;
        }
        PdfValue trailer;
        const bool table = take(all, place, "xref");
        if (table ? !read_table(place, &trailer) : !read_stream_table(place, &trailer)) {
            return false;
        }
        if (seen.size() == 1) {
            start_ = *next;
            stream_table_ = !table;
            trailer_ = trailer;
        }
        // The newer programs find more objects here than the older ones.
        if (const auto also = trailer["XRefStm"].integer(); table && also && *also > 0) {
            PdfValue ignored;
            if (!read_stream_table(header_ + static_cast<std::size_t>(*also), &ignored)) {
                return false;
            }
        }
        const auto before = trailer["Prev"].number();
        next = before && *before >= 0 && *before < static_cast<double>(all.size())
                   ? std::optional(static_cast<std::uint64_t>(*before))
                   : std::nullopt;
    }
    if (seen.empty() || places_.empty()) {
        return false;
    }
    const auto size = trailer_["Size"].integer();
    next_ = std::max(places_.rbegin()->first + 1,
                     size && *size > 0 && std::cmp_less(*size, most_objects)
                         ? static_cast<std::uint32_t>(*size)
                         : 1U);
    return next_ < most_objects;
}

bool PdfFile::read_table(std::size_t at, PdfValue* trailer) {
    const std::string_view all = *bytes_;
    while (!take(all, at, "trailer")) {
        const auto first = take_number(all, at);
        const auto count = take_number(all, at);
        if (!first || !count || *first > most_objects || *count > most_objects) {
            return false;
        }
        for (std::uint64_t i = 0; i < *count; ++i) {
            const auto offset = take_number(all, at);
            const auto generation = take_number(all, at);
            skip_space(all, at);
            if (!offset || !generation || at >= all.size()) {
                return false;
            }
            const char kind = all[at++];
            if (kind != 'n' && kind != 'f') {
                return false;
            }
            places_.try_emplace(static_cast<std::uint32_t>(*first + i),
                                Place{.kind = kind == 'n' ? Place::Kind::Direct : Place::Kind::Free,
                                      .offset = *offset,
                                      .generation = static_cast<std::uint32_t>(*generation)});
        }
    }
    auto value = read_pdf_value(all, at);
    if (!value || value->dict() == nullptr) {
        return false;
    }
    *trailer = std::move(*value);
    return true;
}

bool PdfFile::read_stream_table(std::size_t at, PdfValue* trailer) {
    const std::string_view all = *bytes_;
    const auto number = take_number(all, at);
    if (!number || *number > most_objects || !take_number(all, at) || !take(all, at, "obj")) {
        return false;
    }
    auto value = read_pdf_value(all, at);
    if (!value || !(*value)["Type"].is("XRef") || !take(all, at, "stream")) {
        return false;
    }
    const auto data = content(*value, at);
    const PdfValue::Array* const widths = (*value)["W"].array();
    if (!data || widths == nullptr || widths->size() < 3) {
        return false;
    }
    std::array<std::size_t, 3> width{};
    for (std::size_t i = 0; i < 3; ++i) {
        const auto each = (*widths)[i].integer();
        if (!each || *each < 0 || *each > 8) {
            return false;
        }
        width.at(i) = static_cast<std::size_t>(*each);
    }
    const std::size_t row = width[0] + width[1] + width[2];
    if (row == 0) {
        return false;
    }
    PdfValue::Array sections{0, (*value)["Size"]};
    if (const PdfValue::Array* index = (*value)["Index"].array()) {
        sections = *index;
    }
    std::size_t place = 0;
    for (std::size_t i = 0; i + 1 < sections.size(); i += 2) {
        const auto first = sections[i].integer();
        const auto count = sections[i + 1].integer();
        if (!first || !count || *first < 0 || *count < 0 ||
            std::cmp_greater(*first, most_objects) || std::cmp_greater(*count, most_objects)) {
            return false;
        }
        for (std::int64_t j = 0; j < *count && place + row <= data->size(); ++j) {
            std::array<std::uint64_t, 3> field{1, 0, 0};
            for (std::size_t k = 0; k < 3; ++k) {
                for (std::size_t b = 0; b < width.at(k); ++b) {
                    field.at(k) = (b == 0 ? 0 : field.at(k) << 8U) |
                                  static_cast<unsigned char>((*data)[place++]);
                }
            }
            places_.try_emplace(static_cast<std::uint32_t>(*first + j),
                                Place{.kind = field[0] == 1   ? Place::Kind::Direct
                                              : field[0] == 2 ? Place::Kind::Packed
                                                              : Place::Kind::Free,
                                      .offset = field[1],
                                      .generation = static_cast<std::uint32_t>(field[2])});
        }
    }
    *trailer = std::move(*value);
    return true;
}

// `begin` is behind the word "stream".
std::optional<std::string> PdfFile::content(const PdfValue& dict, std::size_t begin) const {
    const std::string_view all = *bytes_;
    if (begin < all.size() && all[begin] == '\r') {
        ++begin;
    }
    if (begin < all.size() && all[begin] == '\n') {
        ++begin;
    }
    const auto length = at(dict["Length"]).integer();
    if (!length || *length < 0 || begin > all.size() ||
        static_cast<std::uint64_t>(*length) > all.size() - begin) {
        return std::nullopt;
    }
    std::string data(all.substr(begin, static_cast<std::size_t>(*length)));
    PdfValue::Array filters;
    PdfValue::Array settings;
    const PdfValue& filter = at(dict["Filter"]);
    const PdfValue& setting = at(dict["DecodeParms"]);
    if (filter.array() != nullptr) {
        filters = *filter.array();
        if (setting.array() != nullptr) {
            settings = *setting.array();
        }
    } else if (!filter.empty()) {
        filters.push_back(filter);
        settings.push_back(setting);
    }
    if (filters.size() > 4) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < filters.size(); ++i) {
        if (!at(filters[i]).is("FlateDecode") && !at(filters[i]).is("Fl")) {
            return std::nullopt;
        }
        auto open = inflated(data);
        if (!open) {
            return std::nullopt;
        }
        data = std::move(*open);
        const PdfValue& how = i < settings.size() ? at(settings[i]) : nothing;
        if (at(how["Predictor"]).integer().value_or(1) >= 10) {
            const auto columns = static_cast<std::size_t>(
                std::clamp<std::int64_t>(at(how["Columns"]).integer().value_or(1), 0, 1'000'001));
            auto plain = unfiltered(data, columns, 1);
            if (!plain) {
                return std::nullopt;
            }
            data = std::move(*plain);
        }
    }
    return data;
}

std::optional<std::pair<PdfValue, std::size_t>> PdfFile::object_at(std::size_t offset,
                                                                   std::uint32_t number) const {
    const std::string_view all = *bytes_;
    std::size_t at = header_ + offset;
    if (offset >= all.size() || at >= all.size() || take_number(all, at) != number ||
        !take_number(all, at) || !take(all, at, "obj")) {
        return std::nullopt;
    }
    auto value = read_pdf_value(all, at);
    return value ? std::optional(std::pair(std::move(*value), at)) : std::nullopt;
}

const PdfFile::Packed* PdfFile::packed(std::uint32_t number) const {
    const auto known = packed_.find(number);
    if (known != packed_.end()) {
        return &known->second;
    }
    Packed& result = packed_[number];
    const PdfValue& dict = load({.number = number});
    const auto data = stream({.number = number});
    const auto count = at(dict["N"]).integer();
    const auto first = at(dict["First"]).integer();
    if (!data || !count || !first || *first < 0 || std::cmp_greater(*first, data->size())) {
        return &result;
    }
    std::size_t at = 0;
    for (std::int64_t i = 0; i < *count; ++i) {
        const auto name = take_number(*data, at);
        const auto offset = take_number(*data, at);
        if (!name || !offset || *name > most_objects || *offset > data->size()) {
            break;
        }
        result.places.emplace_back(static_cast<std::uint32_t>(*name),
                                   static_cast<std::size_t>(*first) +
                                       static_cast<std::size_t>(*offset));
    }
    result.text = *data;
    return &result;
}

const PdfValue& PdfFile::load(PdfValue::Ref ref) const {
    const auto known = loaded_.find(ref.number);
    if (known != loaded_.end()) {
        return known->second;
    }
    const auto place = places_.find(ref.number);
    if (place == places_.end() || !loading_.insert(ref.number).second) {
        return nothing;
    }
    PdfValue value;
    if (place->second.kind == Place::Kind::Direct) {
        if (auto found = object_at(place->second.offset, ref.number)) {
            value = std::move(found->first);
        }
    } else if (place->second.kind == Place::Kind::Packed && place->second.offset <= most_objects) {
        const Packed* const all = packed(static_cast<std::uint32_t>(place->second.offset));
        const auto found = std::ranges::find(all->places, ref.number,
                                             &std::pair<std::uint32_t, std::size_t>::first);
        if (found != all->places.end()) {
            std::size_t at = found->second;
            value = read_pdf_value(all->text, at).value_or(PdfValue());
        }
    }
    loading_.erase(ref.number);
    return loaded_.insert_or_assign(ref.number, std::move(value)).first->second;
}

const PdfValue& PdfFile::at(const PdfValue& value) const {
    const PdfValue* now = &value;
    for (int i = 0; i < 20 && now->ref() != nullptr; ++i) {
        now = &load(*now->ref());
    }
    return now->ref() != nullptr ? nothing : *now;
}

std::optional<std::string> PdfFile::stream(PdfValue::Ref ref) const {
    const auto place = places_.find(ref.number);
    if (place == places_.end() || place->second.kind != Place::Kind::Direct) {
        return std::nullopt;
    }
    auto found = object_at(place->second.offset, ref.number);
    if (!found || !take(*bytes_, found->second, "stream")) {
        return std::nullopt;
    }
    return content(found->first, found->second);
}

void PdfFile::read_pages() {
    struct Above {
        PdfValue media;
        PdfValue crop;
        PdfValue rotate;
    };
    struct Step {
        PdfValue::Ref ref;
        Above above;
    };
    const auto box = [this](const PdfValue& value) -> std::optional<std::array<double, 4>> {
        const PdfValue::Array* const list = at(value).array();
        if (list == nullptr || list->size() < 4) {
            return std::nullopt;
        }
        std::array<double, 4> sides{};
        for (std::size_t i = 0; i < 4; ++i) {
            const auto number = at((*list)[i]).number();
            if (!number || std::abs(*number) > 1e7) {
                return std::nullopt;
            }
            sides.at(i) = *number;
        }
        if (sides[0] > sides[2]) {
            std::swap(sides[0], sides[2]);
        }
        if (sides[1] > sides[3]) {
            std::swap(sides[1], sides[3]);
        }
        return sides[0] < sides[2] && sides[1] < sides[3] ? std::optional(sides) : std::nullopt;
    };
    const PdfValue& root = at(trailer_["Root"]);
    if (root["Pages"].ref() == nullptr) {
        return;
    }
    std::vector<Step> steps{{.ref = *root["Pages"].ref(), .above = {}}};
    std::set<std::uint32_t> seen;
    while (!steps.empty() && pages_.size() < most_pages) {
        const Step step = std::move(steps.back());
        steps.pop_back();
        const PdfValue& node = load(step.ref);
        if (node.dict() == nullptr || !seen.insert(step.ref.number).second) {
            continue;
        }
        Above now = step.above;
        for (const auto& [key, to] :
             {std::pair("MediaBox", &now.media), std::pair("CropBox", &now.crop),
              std::pair("Rotate", &now.rotate)}) {
            if (!node[key].empty()) {
                *to = node[key];
            }
        }
        if (const PdfValue::Array* kids = at(node["Kids"]).array()) {
            for (const PdfValue& kid : *kids | std::views::reverse) {
                if (kid.ref() != nullptr) {
                    steps.push_back({.ref = *kid.ref(), .above = now});
                }
            }
            continue;
        }
        Page page{.ref = step.ref};
        std::array<double, 4> shown = box(now.media).value_or(std::array{0.0, 0.0, 612.0, 792.0});
        if (const auto crop = box(now.crop)) {
            const std::array<double, 4> both{
                std::max(shown[0], (*crop)[0]), std::max(shown[1], (*crop)[1]),
                std::min(shown[2], (*crop)[2]), std::min(shown[3], (*crop)[3])};
            if (both[0] < both[2] && both[1] < both[3]) {
                shown = both;
            }
        }
        page.left = shown[0];
        page.bottom = shown[1];
        page.right = shown[2];
        page.top = shown[3];
        const std::int64_t turned = at(now.rotate).integer().value_or(0) % 360;
        page.turned = static_cast<int>((turned + 360) % 360 / 90 * 90);
        pages_.push_back(page);
    }
}

// ---------------------------------------------------------------- writing

std::string PdfFile::with(const std::string& bytes, const Update& update) {
    std::string result;
    result.reserve(bytes.size() + update.added.size());
    result = bytes;
    for (const auto& [at, length] : update.erased) {
        std::fill_n(result.begin() + static_cast<std::ptrdiff_t>(at), length, ' ');
    }
    return result += update.added;
}

PdfFile::Update PdfFile::update(const std::map<std::uint32_t, Object>& objects,
                                const std::set<std::uint32_t>& erase) const {
    Update result;
    std::string& to = result.added;
    if (!bytes_->ends_with('\n')) {
        to += '\n';
    }
    const auto here = [&] { return bytes_->size() - header_ + to.size(); };
    std::map<std::uint32_t, std::pair<std::uint64_t, std::uint32_t>> written;
    for (const auto& [number, object] : objects) {
        const auto place = places_.find(number);
        const std::uint32_t generation =
            place != places_.end() && place->second.kind == Place::Kind::Direct
                ? place->second.generation
                : 0;
        written[number] = {here(), generation};
        to += std::format("{} {} obj\n", number, generation);
        PdfValue value = object.value;
        std::string content = object.stream.value_or(std::string());
        if (object.stream) {
            if (content.size() > worth_packing && value["Filter"].empty()) {
                if (std::string packed = deflated(content); !packed.empty()) {
                    content = std::move(packed);
                    value.set("Filter", PdfValue::Name{"FlateDecode"});
                }
            }
            value.set("Length", static_cast<std::int64_t>(content.size()));
        }
        value.write(to);
        if (object.stream) {
            to += "\nstream\n" + content + "\nendstream";
        }
        to += "\nendobj\n";
    }

    std::uint32_t size = next_;
    if (!objects.empty()) {
        size = std::max(size, objects.rbegin()->first + 1);
    }
    PdfValue trailer;
    for (const char* key : {"Root", "Info", "ID"}) {
        trailer.set(key, trailer_[key]);
    }
    trailer.set("Prev", static_cast<std::int64_t>(start_));
    const std::uint64_t start = here();
    // The numbers that follow each other are one section.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> sections;
    if (stream_table_) {
        written[size] = {start, 0};
        ++size;
    }
    for (const auto& [number, place] : written) {
        if (!sections.empty() && sections.back().first + sections.back().second == number) {
            ++sections.back().second;
        } else {
            sections.emplace_back(number, 1);
        }
    }
    trailer.set("Size", static_cast<std::int64_t>(size));
    if (stream_table_) {
        std::string table;
        const auto add = [&table](std::uint64_t value, int width) {
            for (int i = width - 1; i >= 0; --i) {
                table += static_cast<char>(value >> static_cast<unsigned>(i * 8));
            }
        };
        PdfValue::Array index;
        for (const auto& [first, count] : sections) {
            index.emplace_back(static_cast<std::int64_t>(first));
            index.emplace_back(static_cast<std::int64_t>(count));
        }
        for (const auto& [number, place] : written) {
            add(1, 1);
            add(place.first, 8);
            add(place.second, 2);
        }
        trailer.set("Type", PdfValue::Name{"XRef"});
        trailer.set("W", PdfValue::Array{1, 8, 2});
        trailer.set("Index", std::move(index));
        trailer.set("Length", static_cast<std::int64_t>(table.size()));
        to += std::format("{} 0 obj\n", size - 1);
        trailer.write(to);
        to += "\nstream\n" + table + "\nendstream\nendobj\n";
    } else {
        to += "xref\n";
        auto next = written.begin();
        for (const auto& [first, count] : sections) {
            to += std::format("{} {}\n", first, count);
            for (std::uint32_t i = 0; i < count; ++i, ++next) {
                to += std::format("{:010} {:05} n \n", next->second.first, next->second.second);
            }
        }
        to += "trailer\n";
        trailer.write(to);
        to += '\n';
    }
    to += std::format("startxref\n{}\n%%EOF\n", start);

    for (const std::uint32_t number : erase) {
        const auto place = places_.find(number);
        if (place == places_.end() || place->second.kind != Place::Kind::Direct) {
            continue;
        }
        if (auto found = object_at(place->second.offset, number)) {
            const std::string_view all = *bytes_;
            std::size_t end = found->second;
            if (take(all, end, "stream")) {
                const auto length = at(found->first["Length"]).integer().value_or(-1);
                if (length < 0 || std::cmp_greater(length, all.size() - end)) {
                    continue;
                }
                end += static_cast<std::size_t>(length);
                const std::size_t mark = all.find("endstream", end);
                if (mark == std::string_view::npos || mark > end + 4) {
                    continue;
                }
                end = mark + 9;
            }
            // "12 0 obj" and "endobj" stay, so a program that builds the table again finds it.
            const std::size_t begin =
                all.find("obj", header_ + static_cast<std::size_t>(place->second.offset)) + 3;
            if (take(all, end, "endobj")) {
                result.erased.emplace_back(begin, end - 6 - begin);
            }
        }
    }
    return result;
}

} // namespace ord
