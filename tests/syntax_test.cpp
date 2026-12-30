// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/brackets.h"
#include "core/lexer.h"
#include "core/syntax.h"

#include <gtest/gtest.h>

#include <map>
#include <random>
#include <string>

namespace ord {
namespace {

// Each part of the text with its kind, like "k:int f:main".
std::string colors(const SyntaxSpans& spans, const Text& text) {
    static const std::map<SyntaxKind, char> letters{
        {SyntaxKind::Keyword, 'k'},     {SyntaxKind::String, 's'},   {SyntaxKind::Number, 'n'},
        {SyntaxKind::Comment, 'c'},     {SyntaxKind::Function, 'f'}, {SyntaxKind::Type, 't'},
        {SyntaxKind::Property, 'p'},    {SyntaxKind::Tag, 'g'},      {SyntaxKind::Attribute, 'a'},
        {SyntaxKind::Punctuation, '.'}, {SyntaxKind::Heading, 'h'},  {SyntaxKind::Escape, 'e'},
        {SyntaxKind::Strong, 'S'},      {SyntaxKind::Emphasis, 'E'}};
    std::string all;
    for (const SyntaxSpan& span : spans) {
        if (span.kind != SyntaxKind::Punctuation) {
            all += all.empty() ? "" : " ";
            all += letters.at(span.kind);
            all += ':' + text.substr(span.begin, span.end - span.begin);
        }
    }
    return all;
}

class Syntax : public testing::Test {
protected:
    void SetUp() override { Grammar::set_folder(ORD_GRAMMAR_FOLDER); }

    static std::string color(std::string_view id, std::string_view content) {
        const Text text(content);
        const auto tree = SyntaxTree::parse(Grammar::of(*language_by_id(id)), text);
        return tree ? colors(tree->spans(0, text.size()), text) : "no tree";
    }
};

TEST_F(Syntax, HasAllGrammars) {
    for (const std::string_view id :
         {"c",          "cpp",   "csharp",    "css",    "go",         "hcl",      "html",   "java",
          "javascript", "json",  "jsonc",     "kotlin", "markdown",   "opentofu", "python", "rust",
          "shell",      "swift", "terraform", "tsx",    "typescript", "yaml",     "zig"}) {
        EXPECT_NE(Grammar::of(*language_by_id(id)), nullptr) << id;
    }
    EXPECT_NE(Grammar::named("markdown_inline"), nullptr);
    EXPECT_EQ(Grammar::of(plain_text()), nullptr);
}

TEST_F(Syntax, ColorsCode) {
    EXPECT_EQ(color("cpp", "int f() { return \"a\\n\"; } // x"),
              "t:int f:f k:return s:\"a e:\\n s:\" c:// x");
    EXPECT_EQ(color("json", "{\"a\": [\"b\", 1, true]}"), "p:\"a\" s:\"b\" n:1 n:true");
    EXPECT_EQ(color("python", "def f(a):\n  return None # c"), "k:def f:f k:return n:None c:# c");
    EXPECT_EQ(color("shell", "if x; then echo \"a\"; fi"), "k:if f:x k:then f:echo s:\"a\" k:fi");
    EXPECT_EQ(color("terraform", "a \"b\" {\n  c = 1 # d\n}"), "k:a t:\"b\" p:c n:1 c:# d");
    EXPECT_EQ(color("yaml", "a: 1 # b\nc: \"d\""), "p:a n:1 c:# b p:c s:\"d\"");
    EXPECT_EQ(color("css", "a { color: red; }").substr(0, 3), "g:a");
}

TEST_F(Syntax, ColorsMostLanguages) {
    const auto has = [](const std::string& all, std::string_view part) {
        EXPECT_NE((' ' + all + ' ').find(' ' + std::string(part) + ' '), std::string::npos)
            << part << " in " << all;
    };
    has(color("typescript", "const a: string = 'b'"), "k:const");
    has(color("typescript", "const a: string = 'b'"), "s:'b'");
    has(color("tsx", "const a = <div class='x'/>"), "g:div");
    has(color("kotlin", "fun f(a: Int) = \"b\" // c"), "k:fun");
    has(color("kotlin", "fun f(a: Int) = \"b\" // c"), "t:Int");
    has(color("kotlin", "fun f(a: Int) = \"b\" // c"), "f:f");
    has(color("swift", "func f() -> Int { return 1 }"), "k:func");
    has(color("swift", "func f() -> Int { return 1 }"), "k:return");
    has(color("rust", "fn f() { let a = 1; }"), "k:fn");
    has(color("go", "func f() { return }"), "k:func");
    has(color("java", "class A { int b; }"), "k:class");
    has(color("csharp", "class A { int b; }"), "k:class");
    has(color("zig", "const a = 1;"), "k:const");
    has(color("javascript", "function f() {}"), "f:f");
    has(color("c", "#include <a.h>\nstruct a b;"), "k:struct");
}

TEST_F(Syntax, ColorsOtherLanguagesInTheText) {
    EXPECT_EQ(color("markdown", "# A\n\n*b* `c` **d**\n"), "e:# h:A E:b s:c S:d");
    EXPECT_EQ(color("markdown", "```py\nif a: 1\n```\n"), "a:py s:\n k:if n:1 s:\n");
    EXPECT_EQ(color("html", "<p>a</p><script>if (1) {}</script>"),
              "g:p g:p g:script k:if n:1 g:script");
}

TEST_F(Syntax, GivesOnlyThePartThatIsWanted) {
    const Text text("int a;\nint b;\nint c;\n");
    const auto tree = SyntaxTree::parse(Grammar::named("cpp"), text);
    EXPECT_EQ(colors(tree->spans(7, 13), text), "t:int");
    EXPECT_TRUE(tree->spans(5, 5).empty());
}

TEST_F(Syntax, GivesOrderedSpansAfterAnyEdit) {
    std::mt19937 random(7);
    const std::string_view parts[] = {"int ", "{",  "}",  "\"",  "// ", "\n",
                                      "a",    "/*", "*/", "(1)", "€"};
    TextBuffer buffer{Text("int main() {\n  return 0;\n}\n")};
    auto tree = SyntaxTree::parse(Grammar::named("cpp"), buffer.text());
    ASSERT_TRUE(tree);
    for (int i = 0; i < 300; ++i) {
        const std::size_t size = buffer.text().size();
        std::size_t at = random() % (size + 1);
        const std::size_t removed = std::min<std::size_t>(random() % 4, size - at);
        const Edit edit{
            .offset = at, .removed = removed, .inserted = parts[random() % std::size(parts)]};
        const Change change = buffer.edit({&edit, 1});
        tree = tree->edited(buffer.text(), change);
        ASSERT_TRUE(tree);
        const auto spans = tree->spans(0, buffer.text().size());
        std::size_t last = 0;
        for (const SyntaxSpan& span : spans) {
            ASSERT_LE(last, span.begin);
            ASSERT_LT(span.begin, span.end);
            last = span.end;
        }
        ASSERT_LE(last, buffer.text().size());
    }
}

TEST_F(Syntax, SurvivesAnyBytes) {
    std::mt19937 random(11);
    for (const std::string_view id : {"markdown", "html", "yaml", "shell", "python", "swift"}) {
        for (int i = 0; i < 20; ++i) {
            std::string bytes(random() % 600, ' ');
            for (char& c : bytes) {
                constexpr std::string_view likely = "\n\n  \t<>`*#-_[](){}:'\"$\\/|&!a1";
                c = random() % 4 != 0 ? likely[random() % likely.size()]
                                      : static_cast<char>(random() % 256);
            }
            const Text text(bytes);
            const auto tree = SyntaxTree::parse(Grammar::of(*language_by_id(id)), text);
            ASSERT_TRUE(tree);
            tree->spans(0, text.size());
        }
    }
}

TEST_F(Syntax, StopsWhenAsked) {
    std::string long_text;
    for (int i = 0; i < 20'000; ++i) {
        long_text += "int a = 1;\n";
    }
    std::stop_source stop;
    stop.request_stop();
    EXPECT_FALSE(SyntaxTree::parse(Grammar::named("cpp"), Text(long_text), stop.get_token()));
}

TEST(SyntaxSpans, MoveWithTheText) {
    const auto after = [](Change change, SyntaxKind kind = SyntaxKind::Keyword) {
        SyntaxSpans spans{{.begin = 10, .end = 20, .kind = kind}};
        move_spans(spans, change);
        return spans.empty() ? std::pair(std::size_t{0}, std::size_t{0})
                             : std::pair(spans[0].begin, spans[0].end);
    };
    using Range = std::pair<std::size_t, std::size_t>;
    EXPECT_EQ(after({.offset = 0, .removed = 2, .inserted = 5}), Range(13, 23));
    EXPECT_EQ(after({.offset = 10, .inserted = 1}), Range(11, 21));
    EXPECT_EQ(after({.offset = 15, .inserted = 1}), Range(10, 21));
    EXPECT_EQ(after({.offset = 20, .inserted = 1}), Range(10, 20));
    EXPECT_EQ(after({.offset = 20, .inserted = 1}, SyntaxKind::Comment), Range(10, 21));
    EXPECT_EQ(after({.offset = 5, .removed = 10, .inserted = 1}), Range(6, 11));
    EXPECT_EQ(after({.offset = 15, .removed = 10}), Range(10, 15));
    EXPECT_EQ(after({.offset = 5, .removed = 20}), Range(0, 0));
    EXPECT_EQ(after({.offset = 30, .removed = 1}), Range(10, 20));
}

std::string simple(std::string_view id, std::string_view content) {
    const Text text(content);
    return colors(simple_spans(*language_by_id(id), text, 0, text.size()), text);
}

TEST(Brackets, FindTheOtherOne) {
    const Text text("f(a[1], \")\") { (x }");
    const SyntaxSpans spans{{.begin = 8, .end = 11, .kind = SyntaxKind::String}};
    using Pair = std::optional<BracketPair>;
    EXPECT_EQ(matching_bracket(text, 1, spans), Pair({.bracket = 1, .match = 11}));
    EXPECT_EQ(matching_bracket(text, 2, spans), Pair({.bracket = 1, .match = 11}));
    EXPECT_EQ(matching_bracket(text, 12, spans), Pair({.bracket = 11, .match = 1}));
    EXPECT_EQ(matching_bracket(text, 6, spans), Pair({.bracket = 5, .match = 3}));
    EXPECT_EQ(matching_bracket(text, 9, spans), std::nullopt);  // in a string
    EXPECT_EQ(matching_bracket(text, 16, spans), std::nullopt); // has no other one
    EXPECT_EQ(matching_bracket(Text(), 0, {}), std::nullopt);
}

TEST(Lexer, ColorsFormatsWithoutAGrammar) {
    EXPECT_EQ(simple("toml", "[a.b] # c\nd = \"e\" # f\ng = 1\nh = true"),
              "h:[a.b] c:# c p:d  s:\"e\" c:# f p:g  n:1 p:h  n:true");
    EXPECT_EQ(simple("ini", "; a\n[b]\nc=d"), "c:; a h:[b] p:c");
    EXPECT_EQ(simple("xml", "<!-- a --><b c=\"d\">e &lt;</b>"),
              "c:<!-- a --> g:b a:c s:\"d\" e:&lt; g:b");
    EXPECT_EQ(simple("sql", "SELECT a FROM b -- c\nWHERE d = 'e' /* f */"),
              "k:SELECT k:FROM c:-- c k:WHERE s:'e' c:/* f */");
    EXPECT_EQ(simple("csv", "a,1.5,\"b, c\"\n"), "n:1.5 s:\"b, c\"");
    EXPECT_EQ(simple("diff", "--- a\n+++ b\n@@ -1 @@\n c\n-d\n+e\n"),
              "k:--- a k:+++ b f:@@ -1 @@ g:-d s:+e");
    EXPECT_EQ(simple("ruby", "def a\n  \"b\" # c\nend"), "k:def s:\"b\" c:# c k:end");
    EXPECT_EQ(simple("dockerfile", "FROM a\nRUN b"), "k:FROM k:RUN");
    EXPECT_EQ(simple("makefile", "a: b\n\tc\nD = e"), "f:a p:D ");
    EXPECT_EQ(simple("batch", "REM a\necho b"), "c:REM a k:echo");
    EXPECT_EQ(simple("powershell", "if ($a -eq 1) { }"), "k:if k:-eq n:1");
    EXPECT_EQ(simple("objc", "@interface A\n// b"), "k:@interface c:// b");
    EXPECT_EQ(simple("calendar", "BEGIN:VEVENT\nDTSTART:2026"), "p:BEGIN p:DTSTART n:2026");
    EXPECT_EQ(simple("mail", "Subject: a\n\n> b"), "p:Subject c:> b");
    EXPECT_EQ(simple("text", "if 1 \"a\""), "");
}

TEST(Lexer, ColorsAPartInTheMiddleOfALargeText) {
    std::string content;
    for (int i = 0; i < 100'000; ++i) {
        content += "{\"key\": 12}\n";
    }
    const Text text(content);
    const std::size_t line = text.line_start(70'000);
    EXPECT_EQ(colors(simple_spans(*language_by_id("json"), text, line, line + 11), text),
              "p:\"key\" n:12");
}

TEST(Lexer, SurvivesAnyBytes) {
    std::mt19937 random(5);
    for (const Language& language : languages()) {
        for (int i = 0; i < 30; ++i) {
            std::string bytes(random() % 400, ' ');
            for (char& c : bytes) {
                constexpr std::string_view likely = "\n\n  \t<>`*#-_[](){}:'\"$\\/|&!a1=;,@";
                c = random() % 4 != 0 ? likely[random() % likely.size()]
                                      : static_cast<char>(random() % 256);
            }
            const Text text(bytes);
            const std::size_t begin = random() % (bytes.size() + 1);
            std::size_t last = begin;
            for (const SyntaxSpan& span : simple_spans(language, text, begin, bytes.size())) {
                ASSERT_LE(last, span.begin) << language.id;
                ASSERT_LT(span.begin, span.end) << language.id;
                last = span.end;
            }
            ASSERT_LE(last, bytes.size());
        }
    }
}

} // namespace
} // namespace ord
