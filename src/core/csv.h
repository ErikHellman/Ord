// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace ord {

// A number with a decimal point or comma, and maybe with separators between thousands
std::optional<double> parse_number(std::string_view text, char decimal);

// The rows of a CSV text. It holds the text, and only the places of the cells.
class CsvTable {
public:
    static constexpr std::string_view separators = ",;\t|";
    static constexpr std::size_t most_columns = 2000;
    static constexpr std::size_t largest_text = 50'000'000;

    // The one that gives the most even rows, or a comma
    static char detect_separator(std::string_view text);
    // Nothing if it was stopped.
    static std::shared_ptr<const CsvTable> read(std::string text, char separator, bool header,
                                                const std::stop_token& stop = {});

    char separator() const { return separator_; }
    bool has_header() const { return header_; }
    std::size_t columns() const { return columns_; }
    // Without the header
    std::size_t rows() const { return row_cells_.size() - 1 - (header_ ? 1 : 0); }
    // The line in the text, from 0
    std::size_t line(std::size_t row) const { return lines_[row + (header_ ? 1 : 0)]; }
    // The last row that begins at this line or before it
    std::size_t row_at_line(std::size_t line) const;
    // Exactly as the file has it, but without its quotes. Empty if the row is too short.
    std::string cell(std::size_t row, std::size_t column) const;
    std::string name(std::size_t column) const; // of the header, or empty

    // All cells that are not empty are numbers, and at least one is.
    bool is_number(std::size_t column) const { return facts_[column].number; }
    char decimal(std::size_t column) const { return facts_[column].decimal; }
    std::optional<double> number(std::size_t row, std::size_t column) const {
        return parse_number(cell(row, column), decimal(column));
    }

    // The line of a quote that never closes. It counts as plain text.
    std::optional<std::size_t> open_quote() const { return open_quote_; }
    bool has_more_columns() const { return more_columns_; }

private:
    struct Range {
        std::uint32_t begin;
        std::uint32_t end;
    };
    struct Facts {
        bool number = false;
        char decimal = '.';
    };
    std::string clean(Range range) const;
    std::string cell_of(std::size_t row, std::size_t column) const; // with the header
    void find_facts();

    std::string text_;
    char separator_ = ',';
    bool header_ = true;
    std::size_t columns_ = 0;
    std::vector<Range> cells_;
    std::vector<std::uint32_t> row_cells_; // the first cell of each row, and the end
    std::vector<std::uint32_t> lines_;
    std::vector<Facts> facts_;
    std::optional<std::size_t> open_quote_;
    bool more_columns_ = false;
};

struct CsvFilter {
    enum class Condition : std::uint8_t {
        None,
        Contains,
        ContainsNot,
        Is,
        StartsWith,
        EndsWith,
        Equal,
        NotEqual,
        Less,
        LessOrEqual,
        Greater,
        GreaterOrEqual,
        Between,
        Empty,
        NotEmpty,
    };
    Condition condition = Condition::None;
    std::string text;
    std::optional<double> number;
    std::optional<double> to;     // for Between
    std::set<std::string> hidden; // values

    bool is_on() const;
    bool operator==(const CsvFilter&) const = default;
};

struct CsvOrder {
    std::size_t column = 0;
    bool descending = false;
    bool operator==(const CsvOrder&) const = default;
};

// Makes texts the same that differ only in case or accents.
using FoldText = std::function<std::string(std::string_view)>;

// The rows that pass all filters, in this order. Empty cells are always last. Rows with equal
// cells keep the order of the file.
std::vector<std::uint32_t> csv_rows(const CsvTable& table,
                                    const std::map<std::size_t, CsvFilter>& filters,
                                    const std::optional<CsvOrder>& order, const FoldText& fold,
                                    const std::stop_token& stop = {});

struct CsvValue {
    std::string value;
    std::size_t rows = 0;
};
// The different values of a column, as they sort. Only those of rows that pass the filters of the
// other columns.
std::vector<CsvValue> csv_values(const CsvTable& table, std::size_t column,
                                 const std::map<std::size_t, CsvFilter>& filters,
                                 const FoldText& fold, const std::stop_token& stop = {});

} // namespace ord
