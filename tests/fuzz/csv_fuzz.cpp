// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/csv.h"
#include "fuzz.h"

#include <algorithm>

// Each row keeps its line, and a sort loses no row.
int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    if (size > 4000) {
        return 0;
    }
    const std::string text(reinterpret_cast<const char*>(data), size);
    const char separator = ord::CsvTable::detect_separator(text);
    const auto table = ord::CsvTable::read(text, separator, size % 2 == 0);
    const auto same = [](std::string_view cell) { return std::string(cell); };
    const auto rows = ord::csv_rows(*table, {}, ord::CsvOrder{.column = 0}, same);
    fuzz::check(rows.size() == table->rows());
    for (std::size_t row = 0; row < table->rows(); ++row) {
        for (std::size_t column = 0; column < std::min<std::size_t>(table->columns(), 20);
             ++column) {
            static_cast<void>(table->cell(row, column));
        }
        fuzz::check(table->row_at_line(table->line(row)) == row);
    }
    static_cast<void>(ord::csv_values(*table, 0, {}, same));
    return 0;
}
