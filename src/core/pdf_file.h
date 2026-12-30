// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <expected>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace ord {

// One of the values that a PDF consists of
class PdfValue {
public:
    struct Name {
        std::string name; // without the slash
        bool operator==(const Name&) const = default;
    };
    struct Ref {
        std::uint32_t number = 0;
        std::uint32_t generation = 0;
        auto operator<=>(const Ref&) const = default;
    };
    using Array = std::vector<PdfValue>;
    using Entry = std::pair<std::string, PdfValue>;
    using Dict = std::vector<Entry>; // in the order of the file

    PdfValue() = default;
    // NOLINTBEGIN(google-explicit-constructor): so that lists of values are easy to read
    PdfValue(bool value) : value_(value) {}
    PdfValue(int value) : value_(std::int64_t{value}) {}
    PdfValue(std::int64_t value) : value_(value) {}
    PdfValue(double value) : value_(value) {}
    PdfValue(Name value) : value_(std::move(value)) {}
    PdfValue(Ref value) : value_(value) {}
    PdfValue(std::string value) : value_(std::move(value)) {}
    PdfValue(Array value) : value_(std::move(value)) {}
    PdfValue(Dict value) : value_(std::move(value)) {}
    // NOLINTEND(google-explicit-constructor)

    bool empty() const { return std::holds_alternative<std::monostate>(value_); }
    const Name* name() const { return std::get_if<Name>(&value_); }
    bool is(std::string_view wanted) const { return name() != nullptr && name()->name == wanted; }
    const Ref* ref() const { return std::get_if<Ref>(&value_); }
    const std::string* string() const { return std::get_if<std::string>(&value_); }
    const Array* array() const { return std::get_if<Array>(&value_); }
    const Dict* dict() const { return std::get_if<Dict>(&value_); }
    std::optional<double> number() const;
    std::optional<std::int64_t> integer() const;

    // An entry of a dictionary, or null
    const PdfValue& operator[](std::string_view key) const;
    // Makes it a dictionary if it is none. Null removes the entry.
    void set(std::string_view key, PdfValue value);

    void write(std::string& to) const;
    bool operator==(const PdfValue&) const = default;

private:
    std::variant<std::monostate, bool, std::int64_t, double, Name, Ref, std::string, Array, Dict>
        value_;
};

// The structure of a PDF, to read parts of it and to add new ones. A change never writes the
// file again: it adds objects at the end, as the standard describes, so all else stays as it is.
class PdfFile {
public:
    enum class Error : std::uint8_t { Damaged, Encrypted };
    struct Object {
        PdfValue value;
        std::optional<std::string> stream; // its bytes, without a filter
    };
    // A page with what it has from the pages above it
    struct Page {
        PdfValue::Ref ref;
        double left = 0, bottom = 0, right = 612, top = 792; // what shows
        int turned = 0;                                      // 0, 90, 180 or 270, clockwise
    };
    // What to write: the bytes at the end, and the places before it to fill with spaces
    struct Update {
        std::string added;
        std::vector<std::pair<std::size_t, std::size_t>> erased; // places and lengths
    };

    static std::expected<PdfFile, Error> open(std::shared_ptr<const std::string> bytes);

    const std::string& bytes() const { return *bytes_; }
    const PdfValue& trailer() const { return trailer_; }
    const std::vector<Page>& pages() const { return pages_; }

    // An object of the file, or null
    const PdfValue& load(PdfValue::Ref ref) const;
    // The value itself, or the object that it refers to
    const PdfValue& at(const PdfValue& value) const;
    // The content of a stream, or nothing if Ord cannot read its filters
    std::optional<std::string> stream(PdfValue::Ref ref) const;

    std::uint32_t next_number() const { return next_; }
    // The objects by their number. New numbers begin at next_number(). Objects in `erase` are
    // filled with spaces if they have a place of their own, so what they said is really gone.
    Update update(const std::map<std::uint32_t, Object>& objects,
                  const std::set<std::uint32_t>& erase) const;
    static std::string with(const std::string& bytes, const Update& update);
    const std::shared_ptr<const std::string>& shared() const { return bytes_; }

private:
    struct Place {
        enum class Kind : std::uint8_t { Free, Direct, Packed };
        Kind kind = Kind::Free;
        std::uint64_t offset = 0;     // or the number of the object stream
        std::uint32_t generation = 0; // or the index in it
    };
    struct Packed {
        std::string text;
        std::vector<std::pair<std::uint32_t, std::size_t>> places;
    };
    PdfFile() = default;
    bool read_places();
    bool read_table(std::size_t at, PdfValue* trailer);
    bool read_stream_table(std::size_t at, PdfValue* trailer);
    void read_pages();
    std::optional<std::string> content(const PdfValue& dict, std::size_t begin) const;
    // The value at a place, and where it ends
    std::optional<std::pair<PdfValue, std::size_t>> object_at(std::size_t offset,
                                                              std::uint32_t number) const;
    const Packed* packed(std::uint32_t number) const;

    std::shared_ptr<const std::string> bytes_;
    std::size_t header_ = 0; // Places count from here.
    std::size_t start_ = 0;  // of the newest table
    bool stream_table_ = false;
    std::uint32_t next_ = 1;
    PdfValue trailer_;
    std::map<std::uint32_t, Place> places_;
    std::vector<Page> pages_;
    mutable std::map<std::uint32_t, PdfValue> loaded_;
    mutable std::map<std::uint32_t, Packed> packed_;
    mutable std::set<std::uint32_t> loading_; // so that a circle ends
};

// Reads one value. `at` goes behind it. Nothing if there is none.
std::optional<PdfValue> read_pdf_value(std::string_view text, std::size_t& at);

} // namespace ord
