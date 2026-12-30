// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/format/format.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <fstream>

using namespace ord;

namespace {

std::string layout(std::string_view language, std::string_view text, FormatRules rules = {}) {
    const Formatted result = format_text(*language_by_id(language), text, rules);
    if (!result) {
        return "! " + std::string(result.error().message) + " @" +
               std::to_string(result.error().offset.value_or(9999));
    }
    // A second time changes nothing.
    const Formatted again = format_text(*language_by_id(language), *result, rules);
    EXPECT_TRUE(again.has_value()) << *result;
    if (again) {
        EXPECT_EQ(*again, *result);
    }
    return *result;
}
constexpr FormatRules prettier{.prettier = true};

} // namespace

TEST(Format, Json) {
    EXPECT_EQ(layout("json", R"({"a":1,"b":[1,2,{}],"c":{"d":[]}, "e":[{"f":1.50}]})"), R"({
  "a": 1,
  "b": [1, 2, {}],
  "c": {
    "d": []
  },
  "e": [
    {
      "f": 1.50
    }
  ]
}
)");
    EXPECT_EQ(layout("json", "[1,\n\n2]", {.width = 5}), "[\n  1,\n\n  2\n]\n");
    EXPECT_EQ(layout("json", "{\"a\":[1]}", {.indentation = {.tabs = true}}),
              "{\n\t\"a\": [1]\n}\n");
    EXPECT_EQ(layout("json", " \"x\" "), "\"x\"\n");
}

TEST(Format, JsonWithComments) {
    EXPECT_EQ(layout("jsonc", "// top\n{ // open\n'a':1, // one\n/* b */ b:2,\n\n// last\n}//end"),
              "// top\n{\n  // open\n  'a': 1, // one\n  /* b */ b: 2,\n\n  // last\n} //end\n");
    EXPECT_EQ(layout("jsonc", "[1,2,]"), "[1, 2]\n");
    EXPECT_EQ(layout("jsonc", "[+1, .5, 0xFF, NaN, 'a\\\nb']"),
              "[\n  +1,\n  .5,\n  0xFF,\n  NaN,\n  'a\\\nb'\n]\n");
}

TEST(Format, JsonErrors) {
    EXPECT_EQ(layout("json", "{\"a\" 1}"), "! A colon must be here @5");
    EXPECT_EQ(layout("json", "{\"a\": 1"), "! This { has no } @0");
    EXPECT_EQ(layout("json", "{\"a\": 01}"), "! This is not a value of JSON @6");
    EXPECT_EQ(layout("json", "{'a': 1}"), "! A name in quotes must be here @1");
    EXPECT_EQ(layout("json", "{\"a\": 1}\n{\"a\": 2}"),
              "! This text has more than one JSON value, one after another @9");
    EXPECT_EQ(layout("json", std::string(1000, '[')), "! The lists in lists are too deep @200");
}

TEST(Format, JsonAsPrettierDoes) {
    EXPECT_EQ(layout("json", R"({"a":{"b":1},"c":[{"d":1,"e":2},{"d":3,"e":4}]})", prettier),
              R"({
  "a": { "b": 1 },
  "c": [
    { "d": 1, "e": 2 },
    { "d": 3, "e": 4 }
  ]
}
)");
    EXPECT_EQ(layout("json", "{\n\"a\":1}", prettier), "{\n  \"a\": 1\n}\n");
    EXPECT_EQ(layout("json", "[11,22,33,44]", {.width = 10, .prettier = true}),
              "[\n  11, 22,\n  33, 44\n]\n");
    EXPECT_EQ(layout("jsonc", "[{a:1,b:2},{a:1,b:2}]", prettier),
              "[\n  { a: 1, b: 2 },\n  { a: 1, b: 2 },\n]\n");
}

TEST(Format, Toml) {
    EXPECT_EQ(layout("toml", R"(# top
a=1   # one


  b . "c"  = 'x'
[ t ]
when=1979-05-27 07:32:00
p = { x=1,y = [1,2] }
long = [ "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "ccccccccccccc" ]
c = [ 1, # first
2 ]
[[ list ]]
s = """
  a
  b""")"),
              R"(# top
a = 1 # one

b."c" = 'x'
[t]
when = 1979-05-27 07:32:00
p = { x = 1, y = [1, 2] }
long = [
  "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
  "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",
  "ccccccccccccc",
]
c = [
  1, # first
  2,
]
[[list]]
s = """
  a
  b"""
)");
    EXPECT_EQ(layout("toml", "a = b"), "! A text must be in quotes @4");
    EXPECT_EQ(layout("toml", "a = 1 2"), "! Nothing can come after the value on this line @6");
    EXPECT_EQ(layout("toml", "[a"), "! The name of the section has no end @2");
}

TEST(Format, Xml) {
    EXPECT_EQ(layout("xml", "<?xml version='1.0'?><!DOCTYPE a [<!ENTITY b \">\">]>"
                            "<a  x = \"1\"  y='2'><b>text <i>x</i> </b>\n\n<c/><d> </d><e ></e>"
                            "<!-- n --><f><g/></f></a>"),
              R"(<?xml version='1.0'?>
<!DOCTYPE a [<!ENTITY b ">">]>
<a x="1" y='2'>
  <b>text <i>x</i> </b>

  <c/>
  <d> </d>
  <e></e>
  <!-- n -->
  <f>
    <g/>
  </f>
</a>
)");
    EXPECT_EQ(layout("xml", "<a xml:space='preserve'> <b/> </a>"),
              "<a xml:space='preserve'> <b/> </a>\n");
    EXPECT_EQ(layout("xml", "<a one='1' two='2'><b/></a>", {.width = 18}),
              "<a\n  one='1'\n  two='2'>\n  <b/>\n</a>\n");
    EXPECT_EQ(layout("xml", "<a><b></a>"), "! This does not close the element before it @6");
    EXPECT_EQ(layout("xml", "<a><b/>"), "! This element has no end @0");
    EXPECT_EQ(layout("xml", "<a/><b/>"), "! Only one element can contain all others @4");
}

TEST(Format, Yaml) {
    EXPECT_EQ(layout("yaml", R"(# top
a:   1
b:
    c:  [ 1,2 , {x: y} ]   # flow
    d:
    - one
    -   two:  2
        three: 3


    # about e
    e: |
        text
          more

        end
f:
      - x
      -  - nested
         - list
g: &anchor
    h: !tag v
    <<: *anchor
long: this text
   has two lines
"q": 'it''s'
empty:
)"),
              R"(# top
a: 1
b:
  c: [1, 2, { x: y }] # flow
  d:
  - one
  - two: 2
    three: 3

  # about e
  e: |
    text
      more

    end
f:
  - x
  - - nested
    - list
g: &anchor
  h: !tag v
  <<: *anchor
long: this text
  has two lines
"q": 'it''s'
empty:
)");
}

TEST(Format, YamlDocumentsAndComments) {
    EXPECT_EQ(layout("yaml", "%YAML 1.2\n---\na: 1\n---\n- b # c\n# d\n...\n"),
              "%YAML 1.2\n---\na: 1\n---\n- b # c\n# d\n...\n");
    EXPECT_EQ(layout("yaml", "a:\n    b: 1\n    # in b\n# in a\nc: # why\n    d: 1\n"),
              "a:\n  b: 1\n  # in b\n# in a\nc: # why\n  d: 1\n");
    EXPECT_EQ(layout("yaml", "- # one\n  a: 1\n- |2-\n    x\n"), "- # one\n  a: 1\n- |2-\n    x\n");
    EXPECT_EQ(layout("yaml", "run: echo ${{ x }}\n"), "run: echo ${{ x }}\n");
}

TEST(Format, YamlAsPrettierDoes) {
    EXPECT_EQ(layout("yaml", "a: 'x'\nb: 'it''s'\nc: 'say \"x\"'\nd: ['y']\n", prettier),
              "a: \"x\"\nb: \"it's\"\nc: 'say \"x\"'\nd: [\"y\"]\n");
    EXPECT_EQ(layout("yaml", "a: \"x\"\nb: \"it's\"\n", {.prettier = true, .single_quote = true}),
              "a: 'x'\nb: \"it's\"\n");
}

TEST(Format, YamlErrors) {
    EXPECT_EQ(layout("yaml", "a: {{ x }}\n"), "! Ord does not format YAML templates with {{ }} @3");
    EXPECT_EQ(layout("yaml", "? a\n: b\n"), "! Ord does not format YAML with ? names @0");
    EXPECT_EQ(layout("yaml", "a:\n  b: 1\n c: 2\n"),
              "! The indentation of this line fits to nothing @11");
    EXPECT_EQ(layout("yaml", "a:\n\tb: 1\n"), "! A tab cannot indent YAML @3");
    EXPECT_EQ(layout("yaml", "a: b: c\n"), "! A name with a value cannot be here @4");
    EXPECT_EQ(layout("yaml", "# prettier-ignore\na:   1\n"),
              "! A text with a prettier-ignore comment stays as it is @0");
}

TEST(Format, APartKeepsItsPlace) {
    FormatRules rules{.part = true, .base = "    "};
    const auto part = [&](std::string_view language, std::string_view text) {
        return format_text(*language_by_id(language), text, rules).value_or("!");
    };
    EXPECT_EQ(part("json", "    {\"a\":1}"), "{\n      \"a\": 1\n    }");
    EXPECT_EQ(part("yaml", "    a:   1\n    b:\n        c: 2"), "a: 1\n    b:\n      c: 2");
    EXPECT_EQ(part("xml", "<a><b/></a><c/>"), "<a>\n      <b/>\n    </a>\n    <c/>");
}

TEST(Format, FindsTheLanguageOfAPlainText) {
    EXPECT_EQ(language_to_format(" {}")->id, "json");
    EXPECT_EQ(language_to_format("<a/>")->id, "xml");
    EXPECT_EQ(language_to_format("hello"), nullptr);
}

TEST(Format, ReadsTheRulesOfTheFolder) {
    std::string name = testing::TempDir() + "ord-format-XXXXXX";
    const std::filesystem::path folder = mkdtemp(name.data());
    std::filesystem::create_directories(folder / "a/b");
    const auto put = [&](const char* file, const char* text) {
        std::ofstream(folder / file) << text;
    };
    const auto read = [&](const char* file) {
        return read_format_rules(folder / file, {}, {}, Indentation{.width = 3});
    };
    EXPECT_FALSE(read("a/b/x.json").prettier);
    EXPECT_EQ(read("a/b/x.json").indentation.width, 3);
    put(".prettierrc", "tabWidth: 4\nprintWidth: 100\noverrides:\n  - files: '*.yaml'\n"
                       "    options:\n      singleQuote: true\n      tabWidth: 2\n");
    EXPECT_TRUE(read("a/b/x.json").prettier);
    EXPECT_EQ(read("a/b/x.json").indentation.width, 4);
    EXPECT_EQ(read("a/b/x.json").width, 100);
    EXPECT_FALSE(read("a/b/x.json").single_quote);
    EXPECT_TRUE(read("a/b/x.yaml").single_quote);
    EXPECT_EQ(read("a/b/x.yaml").indentation.width, 2);
    put("a/package.json", R"({"prettier": {"useTabs": true, "endOfLine": "crlf"}})");
    EXPECT_TRUE(read("a/b/x.json").indentation.tabs);
    EXPECT_EQ(read("a/b/x.json").line_ending, LineEnding::CrLf);
    put("a/b/prettier.config.js", "throw 1"); // a program, which nothing runs
    EXPECT_TRUE(read("a/b/x.json").prettier);
    EXPECT_FALSE(read("a/b/x.json").indentation.tabs);
    std::filesystem::remove_all(folder);
}
