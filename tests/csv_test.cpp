// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/csv.h"

#include <gtest/gtest.h>

using namespace ord;

namespace {

std::string lower(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    }
    return result;
}

std::shared_ptr<const CsvTable> table(std::string text, bool header = true) {
    const char separator = CsvTable::detect_separator(text);
    return CsvTable::read(std::move(text), separator, header);
}

std::string column(const CsvTable& table, std::size_t column,
                   const std::vector<std::uint32_t>& rows) {
    std::string all;
    for (const std::uint32_t row : rows) {
        all += table.cell(row, column) + " ";
    }
    return all;
}

} // namespace

TEST(Csv, FindsTheSeparator) {
    EXPECT_EQ(CsvTable::detect_separator("a,b,c\n1,2,3\n"), ',');
    EXPECT_EQ(CsvTable::detect_separator("a;b\n1,5;2,5\n3,5;4,5\n"), ';');
    EXPECT_EQ(CsvTable::detect_separator("a\tb\n1\t2, and more\n"), '\t');
    EXPECT_EQ(CsvTable::detect_separator("a|b|c\n1|2|3"), '|');
    EXPECT_EQ(CsvTable::detect_separator("\"a;b;c;d\",x\n\"1;2;3;4\",y\n"), ',');
    EXPECT_EQ(CsvTable::detect_separator("one\ntwo\n"), ',');
    EXPECT_EQ(CsvTable::detect_separator(""), ',');
}

TEST(Csv, ReadsQuotesAndLineBreaksInCells) {
    const auto csv = table("name,text\r\nA,\"one, \"\"two\"\"\nthree\"\r\nB,plain\r\n");
    ASSERT_EQ(csv->rows(), 2U);
    EXPECT_EQ(csv->columns(), 2U);
    EXPECT_EQ(csv->name(1), "text");
    EXPECT_EQ(csv->cell(0, 1), "one, \"two\"\nthree");
    EXPECT_EQ(csv->cell(1, 1), "plain");
    EXPECT_EQ(csv->line(0), 1U);
    EXPECT_EQ(csv->line(1), 3U);
    EXPECT_EQ(csv->row_at_line(2), 0U);
    EXPECT_EQ(csv->row_at_line(3), 1U);
    EXPECT_FALSE(csv->open_quote());
}

TEST(Csv, RowsCanHaveTooFewOrTooManyCells) {
    const auto csv = table("a,b\n1\n\n1,2,3\n4,\n");
    ASSERT_EQ(csv->rows(), 3U); // an empty line is none
    EXPECT_EQ(csv->columns(), 3U);
    EXPECT_EQ(csv->cell(0, 1), "");
    EXPECT_EQ(csv->cell(1, 2), "3");
    EXPECT_EQ(csv->line(1), 3U);
    EXPECT_EQ(csv->cell(2, 1), "");
}

TEST(Csv, AQuoteThatNeverClosesIsPlainText) {
    const auto csv = table("a,b\n1,\"two\n3,4\n");
    ASSERT_EQ(csv->rows(), 2U);
    EXPECT_EQ(csv->cell(0, 1), "\"two");
    EXPECT_EQ(csv->open_quote(), 1U);
}

TEST(Csv, AnEmptyTextHasNoRows) {
    EXPECT_EQ(table("")->rows(), 0U);
    EXPECT_EQ(table("a,b\n")->rows(), 0U);
    EXPECT_EQ(table("a,b", false)->rows(), 1U);
    EXPECT_EQ(table("\n\n")->rows(), 0U);
}

TEST(Csv, ReadsNumbers) {
    EXPECT_EQ(parse_number("1,234.5", '.'), 1234.5);
    EXPECT_EQ(parse_number("1.234,5", ','), 1234.5);
    EXPECT_EQ(parse_number("1 234 567", '.'), 1234567);
    EXPECT_EQ(parse_number("1\u202F234,5", ','), 1234.5);
    EXPECT_EQ(parse_number("-.5", '.'), -0.5);
    EXPECT_EQ(parse_number(" +7 ", '.'), 7);
    EXPECT_EQ(parse_number("\u22123", '.'), -3);
    EXPECT_EQ(parse_number("1e+3", '.'), 1000);
    for (const char* text : {"", "1,5", "1,23,456", "1.2.3", "12a", "-", ".", "e5", "1,234,",
                             "0x10", "1 23", "inf", "nan", "1,234 567"}) {
        EXPECT_FALSE(parse_number(text, '.')) << text;
    }
}

TEST(Csv, AColumnHasOneDecimalSign) {
    const auto csv = table("a;b;c;d\n1,5;1,234;1.5;\n2,25;2,345;x;\n");
    EXPECT_TRUE(csv->is_number(0));
    EXPECT_EQ(csv->decimal(0), ',');
    EXPECT_EQ(csv->number(0, 0), 1.5);
    EXPECT_TRUE(csv->is_number(1));
    EXPECT_EQ(csv->number(0, 1), 1234);
    EXPECT_FALSE(csv->is_number(2));
    EXPECT_FALSE(csv->is_number(3));
}

TEST(Csv, SortsNumbersBeforeTextAndEmptyLast) {
    const auto csv = table("a,n\nb,1\n10,2\n,3\nA,4\n9,5\na,6\n");
    EXPECT_EQ(column(*csv, 1, csv_rows(*csv, {}, {}, lower)), "1 2 3 4 5 6 ");
    EXPECT_EQ(column(*csv, 1, csv_rows(*csv, {}, CsvOrder{.column = 0}, lower)), "5 2 4 6 1 3 ");
    EXPECT_EQ(column(*csv, 1, csv_rows(*csv, {}, CsvOrder{.column = 0, .descending = true}, lower)),
              "1 4 6 2 5 3 ");
}

TEST(Csv, Filters) {
    const auto csv = table("city,n\nOslo,1\nBergen,2\nOSLO,30\n,4\nTromso,x\n");
    using enum CsvFilter::Condition;
    const auto rows = [&](const std::map<std::size_t, CsvFilter>& filters) {
        return column(*csv, 1, csv_rows(*csv, filters, {}, lower));
    };
    EXPECT_EQ(rows({{0, {.condition = Contains, .text = "SLO"}}}), "1 30 ");
    EXPECT_EQ(rows({{0, {.condition = ContainsNot, .text = "o"}}}), "2 4 ");
    EXPECT_EQ(rows({{0, {.condition = Is, .text = "oslo"}}}), "1 30 ");
    EXPECT_EQ(rows({{0, {.condition = EndsWith, .text = "so"}}}), "x ");
    EXPECT_EQ(rows({{0, {.condition = Empty}}}), "4 ");
    EXPECT_EQ(rows({{1, {.condition = Greater, .number = 1}}}), "2 30 4 ");
    EXPECT_EQ(rows({{1, {.condition = Between, .number = 2, .to = 4}}}), "2 4 ");
    EXPECT_EQ(rows({{1, {.condition = NotEqual, .number = 2}}}), "1 30 4 x ");
    EXPECT_EQ(rows({{0, {.hidden = {"Oslo", ""}}}}), "2 30 x ");
    EXPECT_EQ(rows({{0, {.condition = Is, .text = "oslo"}}, {1, {.condition = Less, .number = 5}}}),
              "1 ");
    EXPECT_FALSE(CsvFilter{.condition = Contains}.is_on());
    EXPECT_EQ(rows({{0, {.condition = Contains}}}), "1 2 30 4 x ");
}

TEST(Csv, CountsTheValuesOfRowsThatPassTheOtherFilters) {
    const auto csv = table("a,n\nb,1\na,2\nb,3\n,4\n");
    const std::map<std::size_t, CsvFilter> filters{
        {0, {.hidden = {"a"}}}, {1, {.condition = CsvFilter::Condition::Less, .number = 4}}};
    const auto values = csv_values(*csv, 0, filters, lower);
    ASSERT_EQ(values.size(), 2U);
    EXPECT_EQ(values[0].value, "a");
    EXPECT_EQ(values[1].value, "b");
    EXPECT_EQ(values[1].rows, 2U);
}
