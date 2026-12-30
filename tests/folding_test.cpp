// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/folding.h"

#include <gtest/gtest.h>

#include <sstream>

using namespace ord;

namespace {

// Lines from 1: "2-4" hides the lines 3 and 4.
std::string show(std::string_view language, std::string_view text) {
    std::ostringstream out;
    for (const Fold& fold : find_folds(*language_by_id(language), text)) {
        out << fold.first + 1 << '-' << fold.last + 1 << (fold.end > fold.last ? "." : "") << ' ';
    }
    return out.str();
}

} // namespace

TEST(Folding, JsonObjectsAndArrays) {
    EXPECT_EQ(show("json", "{\n  \"a\": [\n    1,\n    2\n  ],\n  \"b\": {}\n}\n"), "1-6. 2-4. ");
    EXPECT_EQ(show("json", "{\"a\": \"{\",\n\"b\": 1}\n"), "1-2 ");
    EXPECT_EQ(show("json", "[1, 2]\n"), "");
    EXPECT_EQ(show("json", "[{\n1\n}, {\n2\n}]\n"), "1-4. 3-4. ");
    EXPECT_EQ(show("jsonc", "{ // {\n/* [\n */ 'x{': 1\n}\n"), "1-3. ");
}

TEST(Folding, YamlKeysItemsAndBlocks) {
    EXPECT_EQ(show("yaml", "a:\n  b: 1\n  c:\n    d: 2\n\n# note\ne: 3\n"), "1-4 3-4 ");
    EXPECT_EQ(show("yaml", "list:\n- a: 1\n  b: 2\n- c\nz: 1\n"), "1-4 2-3 ");
    EXPECT_EQ(show("yaml", "run: |\n  # text\n  x:\n    y\nz: 1\n"), "1-4 ");
    EXPECT_EQ(show("yaml", "a:\n  b\n---\nc:\n  d\n"), "1-2 4-5 ");
}

TEST(Folding, SectionsAndArrays) {
    EXPECT_EQ(show("ini", "[a]\nx=1\ny=2\n\n[b]\nz=3\n"), "1-3 5-6 ");
    EXPECT_EQ(show("toml", "k = 1\n[a]\nx = [\n  [1],\n  [2],\n]\n\n[[b]]\ny = '''\n[c]\n'''\n"),
              "2-6 3-5. 8-11 ");
}

TEST(Folding, XmlElementsAndComments) {
    EXPECT_EQ(show("xml", "<?xml version=\"1.0\"?>\n<a>\n  <b x=\">\">\n    t</b>\n  <c/>\n</a>\n"),
              "2-5. 3-4 ");
    EXPECT_EQ(show("xml", "<!-- one\ntwo -->\n<a\n  b=\"1\"\n/>\n"), "1-2 3-4. ");
    EXPECT_EQ(show("xml", "<a>\n<b>\n</a>\n</z>\n"), "1-2. ");
    EXPECT_EQ(show("xml", "<!DOCTYPE a [\n<!ENTITY b \"c\">\n]>\n<a>\n1\n</a>"), "4-5. ");
}

TEST(Folding, HclBlocks) {
    EXPECT_EQ(show("hcl", "resource \"a\" \"b\" {\n  x = <<EOF\n}\nEOF\n  y = [\n    1\n  ]\n}\n"),
              "1-7. 5-6. ");
}

TEST(Folding, OtherFormatsAndLargeTextsDoNotFold) {
    EXPECT_FALSE(can_fold(*language_by_id("cpp")));
    EXPECT_TRUE(can_fold(*language_by_id("json"), Text("{}")));
    EXPECT_FALSE(can_fold(*language_by_id("json"), Text(std::string(20'000, '\n'))));
}

TEST(Folding, CountsTheLinesThatShow) {
    Folded folded;
    folded.set({{.first = 1, .last = 3, .end = 4},
                {.first = 6, .last = 9, .end = 9},
                {.first = 7, .last = 8, .end = 8}});
    EXPECT_EQ(folded.count(), 5U); // 2 3 7 8 9
    EXPECT_EQ(folded.next(1), 4U);
    EXPECT_EQ(folded.previous(4), 1U);
    EXPECT_EQ(folded.next(4), 5U);
    EXPECT_TRUE(folded.hides(8));
    EXPECT_FALSE(folded.hides(6));
    std::size_t index = 0;
    for (const std::size_t line : {0U, 1U, 4U, 5U, 6U, 10U, 11U}) {
        EXPECT_EQ(folded.index_of(line), index);
        EXPECT_EQ(folded.line_at(index), line);
        ++index;
    }
    EXPECT_EQ(folded.index_of(8), 4U);
    EXPECT_TRUE(folded.reveal(8));
    EXPECT_EQ(folded.count(), 2U);
}

TEST(Folding, FoldsMoveWithEditsAndOpenWhenTouched) {
    Folded folded;
    const Fold a{.first = 1, .last = 3, .end = 4};
    const Fold b{.first = 6, .last = 9, .end = 9};
    folded.set({a, b});
    folded.edited(0, 0, 2); // two lines above
    ASSERT_EQ(folded.folds().size(), 2U);
    EXPECT_EQ(folded.folds()[0].first, 3U);
    folded.edited(3, 3, 0); // in the first line
    EXPECT_EQ(folded.folds().size(), 2U);
    folded.edited(4, 4, 0); // in a hidden one
    ASSERT_EQ(folded.folds().size(), 1U);
    EXPECT_EQ(folded.folds()[0].first, 8U);
    folded.edited(12, 12, 1); // below
    EXPECT_EQ(folded.folds()[0].last, 11U);
}
