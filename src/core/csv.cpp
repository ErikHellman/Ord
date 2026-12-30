// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "csv.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <unordered_map>
#include <utility>

namespace ord {
namespace {

constexpr std::size_t rows_to_detect = 200;
constexpr std::size_t stop_check = 1024;

bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

// Where a quoted cell ends: after its closing quote. Nothing if there is none.
std::optional<std::size_t> after_quote(std::string_view text, std::size_t begin) {
    std::size_t at = text.find('"', begin + 1);
    while (at != std::string_view::npos) {
        if (at + 1 >= text.size() || text[at + 1] != '"') {
            return at + 1;
        }
        at = text.find('"', at + 2); // two of them are one in the cell
    }
    return {};
}

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) {
        text.remove_suffix(1);
    }
    return text;
}

// One cell for sorting
struct Key {
    enum class Kind : std::uint8_t { Number, Text, Empty } kind = Kind::Empty;
    double number = 0;
    std::string text;
};

Key key_of(std::string_view cell, char decimal, const FoldText& fold) {
    if (trimmed(cell).empty()) {
        return {};
    }
    if (const auto number = parse_number(cell, decimal)) {
        return {.kind = Key::Kind::Number, .number = *number, .text = {}};
    }
    return {.kind = Key::Kind::Text, .number = 0, .text = fold(cell)};
}

std::strong_ordering compare(const Key& a, const Key& b, bool descending) {
    // Empty cells are last in both directions.
    if (a.kind == Key::Kind::Empty || b.kind == Key::Kind::Empty) {
        return (a.kind == Key::Kind::Empty) <=> (b.kind == Key::Kind::Empty);
    }
    const auto up = a.kind != b.kind              ? a.kind <=> b.kind
                    : a.kind == Key::Kind::Number ? std::strong_order(a.number, b.number)
                                                  : a.text <=> b.text;
    if (descending && std::is_neq(up)) {
        return std::is_lt(up) ? std::strong_ordering::greater : std::strong_ordering::less;
    }
    return up;
}

class Test {
public:
    Test(const CsvTable& table, std::size_t column, const CsvFilter& filter, const FoldText& fold)
        : table_(table), column_(column), filter_(filter), fold_(fold), wanted_(fold(filter.text)) {
    }

    bool passes(std::size_t row) const {
        const std::string cell = table_.cell(row, column_);
        return !filter_.hidden.contains(cell) && holds(cell);
    }

private:
    bool holds(const std::string& cell) const {
        using enum CsvFilter::Condition;
        switch (filter_.condition) {
        case None:
            return true;
        case Empty:
            return trimmed(cell).empty();
        case NotEmpty:
            return !trimmed(cell).empty();
        case Contains:
            return fold_(cell).contains(wanted_);
        case ContainsNot:
            return wanted_.empty() || !fold_(cell).contains(wanted_);
        case Is:
            return wanted_.empty() || fold_(cell) == wanted_;
        case StartsWith:
            return fold_(cell).starts_with(wanted_);
        case EndsWith:
            return fold_(cell).ends_with(wanted_);
        default:
            break;
        }
        if (!filter_.number && !filter_.to) {
            return true; // not typed yet
        }
        const auto number = parse_number(cell, table_.decimal(column_));
        if (filter_.condition == NotEqual) {
            return !filter_.number || !number || *number != *filter_.number;
        }
        if (!number) {
            return false;
        }
        if (filter_.condition == Between) {
            return (!filter_.number || *number >= *filter_.number) &&
                   (!filter_.to || *number <= *filter_.to);
        }
        if (!filter_.number) {
            return true;
        }
        switch (filter_.condition) {
        case Equal:
            return *number == *filter_.number;
        case Less:
            return *number < *filter_.number;
        case LessOrEqual:
            return *number <= *filter_.number;
        case Greater:
            return *number > *filter_.number;
        default:
            return *number >= *filter_.number;
        }
    }

    const CsvTable& table_;
    std::size_t column_;
    const CsvFilter& filter_;
    const FoldText& fold_;
    std::string wanted_;
};

std::vector<Test> tests_of(const CsvTable& table, const std::map<std::size_t, CsvFilter>& filters,
                           const FoldText& fold, std::optional<std::size_t> without = {}) {
    std::vector<Test> tests;
    for (const auto& [column, filter] : filters) {
        if (filter.is_on() && column < table.columns() && column != without) {
            tests.emplace_back(table, column, filter, fold);
        }
    }
    return tests;
}

} // namespace

std::optional<double> parse_number(std::string_view text, char decimal) {
    text = trimmed(text);
    std::string plain; // as from_chars() wants it
    if (!text.empty() && (text.front() == '-' || text.front() == '+')) {
        if (text.front() == '-') {
            plain = '-';
        }
        text.remove_prefix(1);
    }
    // A minus sign and a narrow space of Unicode
    static constexpr std::string_view minus = "\u2212";
    static constexpr std::array<std::string_view, 3> spaces{"\u00A0", "\u202F", "\u2009"};
    if (plain.empty() && text.starts_with(minus)) {
        plain = '-';
        text.remove_prefix(minus.size());
    }
    if (text.empty() || text.size() > 100 || (!is_digit(text.front()) && text.front() != decimal)) {
        return {};
    }
    const char other = decimal == '.' ? ',' : '.';
    std::string_view group; // the separator of the thousands
    std::size_t digits = 0; // since the last separator
    bool fraction = false;
    std::size_t at = 0;
    for (; at < text.size(); ++at) {
        const char c = text[at];
        if (is_digit(c)) {
            plain += c;
            ++digits;
            continue;
        }
        if (c == decimal) {
            if (fraction || (!group.empty() && digits != 3)) {
                return {};
            }
            fraction = true;
            group = {};
            plain += '.';
            digits = 0;
            continue;
        }
        if (c == 'e' || c == 'E') {
            break;
        }
        std::string_view found;
        if (c == other || c == ' ' || c == '\'') {
            found = text.substr(at, 1);
        } else {
            for (const std::string_view space : spaces) {
                if (text.substr(at).starts_with(space)) {
                    found = text.substr(at, space.size());
                }
            }
        }
        const bool right =
            group.empty() ? digits >= 1 && digits <= 3 : digits == 3 && found == group;
        if (found.empty() || fraction || !right) {
            return {};
        }
        group = found;
        digits = 0;
        at += found.size() - 1;
    }
    if ((!group.empty() && digits != 3) || plain.empty() || plain == "-" || plain == "." ||
        plain == "-.") {
        return {};
    }
    if (at < text.size()) { // an exponent
        plain += text.substr(at);
        if (const std::size_t plus = plain.find('+', 1); plus != std::string::npos) {
            plain.erase(plus, 1);
        }
    }
    double value = 0;
    const auto [end, error] = std::from_chars(plain.data(), plain.data() + plain.size(), value);
    if (error != std::errc() || end != plain.data() + plain.size()) {
        return {};
    }
    return value == 0 ? 0 : value; // not -0
}

char CsvTable::detect_separator(std::string_view text) {
    char best = ',';
    double best_score = 0;
    for (const char separator : separators) {
        std::map<std::size_t, std::size_t> counts; // of rows with so many cells
        std::size_t rows = 0;
        std::size_t cells = 1;
        bool begins = true;
        for (std::size_t at = 0; at < text.size() && rows < rows_to_detect; ++at) {
            const char c = text[at];
            if (begins && c == '"') {
                if (const auto end = after_quote(text, at)) {
                    at = *end - 1;
                }
                begins = false;
            } else if (c == separator) {
                ++cells;
                begins = true;
            } else if (c == '\n') {
                ++counts[cells];
                ++rows;
                cells = 1;
                begins = true;
            } else {
                begins = false;
            }
        }
        if (cells > 1) {
            ++counts[cells];
            ++rows;
        }
        for (const auto& [size, count] : counts) {
            if (size > 1) {
                // Rows that are alike count more than many cells.
                const double score =
                    (static_cast<double>(count) / static_cast<double>(rows)) +
                    (0.1 * static_cast<double>(std::min<std::size_t>(size, 10)) / 10);
                if (score > best_score + 1e-9) {
                    best_score = score;
                    best = separator;
                }
            }
        }
    }
    return best;
}

std::shared_ptr<const CsvTable> CsvTable::read(std::string text, char separator, bool header,
                                               const std::stop_token& stop) {
    auto table = std::make_shared<CsvTable>();
    table->text_ = std::move(text);
    table->separator_ = separator;
    const std::string_view all = table->text_;
    std::size_t at = all.starts_with("\xEF\xBB\xBF") ? 3 : 0;
    std::uint32_t line = 0;
    std::size_t cells = 0; // in this row
    std::size_t row_begin = at;
    const auto begin_row = [&] {
        table->row_cells_.push_back(static_cast<std::uint32_t>(table->cells_.size()));
        table->lines_.push_back(line);
        cells = 0;
        row_begin = at;
    };
    const auto add = [&](std::size_t begin, std::size_t end) {
        if (cells < most_columns) {
            table->cells_.push_back(
                {static_cast<std::uint32_t>(begin), static_cast<std::uint32_t>(end)});
            table->columns_ = std::max(table->columns_, ++cells);
        } else {
            table->more_columns_ = true;
        }
    };
    if (at < all.size()) {
        begin_row();
    }
    while (at < all.size()) {
        if (table->lines_.size() % stop_check == 0 && stop.stop_requested()) {
            return {};
        }
        const std::size_t begin = at;
        std::uint32_t breaks = 0;
        if (all[at] == '"' && !table->open_quote_) {
            if (const auto end = after_quote(all, at)) {
                breaks = static_cast<std::uint32_t>(
                    std::ranges::count(all.substr(begin, *end - begin), '\n'));
                at = *end;
            } else {
                table->open_quote_ = line;
            }
        }
        const char ends[3] = {separator, '\n', '\0'};
        at = std::min(all.find_first_of(ends, at), all.size());
        std::size_t end = at;
        const bool row_ends = at == all.size() || all[at] == '\n';
        if (row_ends && end > begin && all[end - 1] == '\r') {
            --end;
        }
        add(begin, end);
        line += breaks;
        if (at == all.size()) {
            break;
        }
        ++at;
        if (row_ends) {
            ++line;
            if (cells == 1 && end == begin) { // an empty line is no row
                table->cells_.pop_back();
                table->row_cells_.pop_back();
                table->lines_.pop_back();
            }
            if (at < all.size()) {
                begin_row();
            }
        } else if (at == all.size()) {
            add(at, at); // after a separator at the end
        }
    }
    table->row_cells_.push_back(static_cast<std::uint32_t>(table->cells_.size()));
    table->header_ = header && !table->lines_.empty();
    if (table->columns_ == 0) {
        table->columns_ = table->lines_.empty() ? 0 : 1;
    }
    table->find_facts();
    if (stop.stop_requested()) {
        return {};
    }
    return table;
}

std::string CsvTable::clean(Range range) const {
    std::string_view raw = std::string_view(text_).substr(range.begin, range.end - range.begin);
    const auto end = raw.starts_with('"') ? after_quote(raw, 0) : std::nullopt;
    if (!end) {
        return std::string(raw);
    }
    std::string result;
    result.reserve(raw.size());
    const std::string_view inside = raw.substr(1, *end - 2);
    for (std::size_t i = 0; i < inside.size(); ++i) {
        result += inside[i];
        if (inside[i] == '"') {
            ++i; // the second one of a pair
        }
    }
    result += raw.substr(*end); // text after the quote, which is wrong but in the file
    return result;
}

std::string CsvTable::cell_of(std::size_t row, std::size_t column) const {
    const std::size_t at = row_cells_[row] + column;
    return at < row_cells_[row + 1] ? clean(cells_[at]) : std::string();
}

std::string CsvTable::cell(std::size_t row, std::size_t column) const {
    return cell_of(row + (header_ ? 1 : 0), column);
}

std::string CsvTable::name(std::size_t column) const {
    return header_ ? cell_of(0, column) : std::string();
}

std::size_t CsvTable::row_at_line(std::size_t line) const {
    const auto first = lines_.begin() + (header_ ? 1 : 0);
    const auto after = std::upper_bound(first, lines_.end(), line);
    return after == first ? 0 : static_cast<std::size_t>(after - first) - 1;
}

void CsvTable::find_facts() {
    struct Seen {
        bool any = false;
        bool point = true;
        bool comma = true;
    };
    std::vector<Seen> seen(columns_);
    for (std::size_t row = header_ ? 1 : 0; row + 1 < row_cells_.size(); ++row) {
        for (std::size_t at = row_cells_[row]; at < row_cells_[row + 1]; ++at) {
            Seen& column = seen[at - row_cells_[row]];
            if (!column.point && !column.comma) {
                continue;
            }
            const std::string cell = clean(cells_[at]);
            if (trimmed(cell).empty()) {
                continue;
            }
            column.any = true;
            column.point = column.point && parse_number(cell, '.');
            column.comma = column.comma && parse_number(cell, ',');
        }
    }
    facts_.clear();
    for (const Seen& column : seen) {
        facts_.push_back({.number = column.any && (column.point || column.comma),
                          .decimal = column.any && !column.point && column.comma ? ',' : '.'});
    }
}

bool CsvFilter::is_on() const {
    using enum Condition;
    if (!hidden.empty() || condition == Empty || condition == NotEmpty) {
        return true;
    }
    return condition != None && (condition < Equal ? !text.empty() : number || to);
}

std::vector<std::uint32_t> csv_rows(const CsvTable& table,
                                    const std::map<std::size_t, CsvFilter>& filters,
                                    const std::optional<CsvOrder>& order, const FoldText& fold,
                                    const std::stop_token& stop) {
    const std::vector<Test> tests = tests_of(table, filters, fold);
    std::vector<std::uint32_t> rows;
    rows.reserve(table.rows());
    for (std::size_t row = 0; row < table.rows(); ++row) {
        if (row % stop_check == 0 && stop.stop_requested()) {
            return {};
        }
        if (std::ranges::all_of(tests, [row](const Test& test) { return test.passes(row); })) {
            rows.push_back(static_cast<std::uint32_t>(row));
        }
    }
    if (!order || order->column >= table.columns()) {
        return rows;
    }
    std::vector<std::pair<Key, std::uint32_t>> keys;
    keys.reserve(rows.size());
    for (const std::uint32_t row : rows) {
        if (keys.size() % stop_check == 0 && stop.stop_requested()) {
            return {};
        }
        keys.emplace_back(
            key_of(table.cell(row, order->column), table.decimal(order->column), fold), row);
    }
    std::ranges::stable_sort(keys, [&](const auto& a, const auto& b) {
        return std::is_lt(compare(a.first, b.first, order->descending));
    });
    std::ranges::transform(keys, rows.begin(), [](const auto& key) { return key.second; });
    return rows;
}

std::vector<CsvValue> csv_values(const CsvTable& table, std::size_t column,
                                 const std::map<std::size_t, CsvFilter>& filters,
                                 const FoldText& fold, const std::stop_token& stop) {
    if (column >= table.columns()) {
        return {};
    }
    const std::vector<Test> tests = tests_of(table, filters, fold, column);
    std::unordered_map<std::string, std::size_t> counts;
    for (std::size_t row = 0; row < table.rows(); ++row) {
        if (row % stop_check == 0 && stop.stop_requested()) {
            return {};
        }
        if (std::ranges::all_of(tests, [row](const Test& test) { return test.passes(row); })) {
            ++counts[table.cell(row, column)];
        }
    }
    std::vector<std::pair<Key, CsvValue>> sorted;
    sorted.reserve(counts.size());
    for (auto& [value, count] : counts) {
        sorted.emplace_back(key_of(value, table.decimal(column), fold),
                            CsvValue{.value = value, .rows = count});
    }
    std::ranges::sort(sorted, [](const auto& a, const auto& b) {
        const auto order = compare(a.first, b.first, false);
        return std::is_neq(order) ? std::is_lt(order) : a.second.value < b.second.value;
    });
    std::vector<CsvValue> values;
    values.reserve(sorted.size());
    for (auto& [key, value] : sorted) {
        values.push_back(std::move(value));
    }
    return values;
}

} // namespace ord
