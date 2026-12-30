// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/edit_commands.h"

#include <gtest/gtest.h>

namespace ord {
namespace {

// Texts have the carets in them: | is a caret, and [ to ] or ] to [ in double form a selection.
struct Marked {
    std::string text;
    Selections selections;
};

Marked parse(std::string_view marked) {
    Marked result;
    std::size_t anchor = 0;
    for (std::size_t i = 0; i < marked.size(); ++i) {
        const std::size_t at = result.text.size();
        if (marked[i] == '|') {
            result.selections.push_back({.anchor = at, .caret = at});
        } else if (marked.substr(i).starts_with("<<")) {
            anchor = at;
            ++i;
        } else if (marked.substr(i).starts_with(">>")) {
            result.selections.push_back({.anchor = anchor, .caret = at});
            ++i;
        } else {
            result.text += marked[i];
        }
    }
    return result;
}

std::string mark(std::string text, const Selections& selections) {
    for (std::size_t i = selections.size(); i-- > 0;) {
        const Selection& selection = selections[i];
        if (selection.empty()) {
            text.insert(selection.caret, "|");
        } else {
            text.insert(selection.end(), ">>");
            text.insert(selection.begin(), "<<");
        }
    }
    return text;
}

template <typename Command>
std::string after(std::string_view marked, Command command) {
    const Marked before = parse(marked);
    TextBuffer buffer{Text(before.text)};
    const EditPlan plan = command(buffer.text(), before.selections);
    const std::vector<Edit> edits = plan.edits();
    if (!edits.empty()) {
        buffer.edit(edits, before.selections);
    }
    return mark(buffer.text().str(), plan.after);
}

constexpr Indentation four{.width = 4};
constexpr Indentation tabs{.tabs = true, .width = 4};

TEST(EditCommands, IndentAtTheCaret) {
    const auto tab = [](Indentation with) {
        return [with](const Text& text, const Selections& at) { return indent(text, at, with); };
    };
    EXPECT_EQ(after("|a", tab(four)), "    |a");
    EXPECT_EQ(after("ab|c", tab(four)), "ab  |c");
    EXPECT_EQ(after("åb|c", tab(four)), "åb  |c");
    EXPECT_EQ(after("ab|c", tab(tabs)), "ab\t|c");
    EXPECT_EQ(after("a<<b>>c", tab(four)), "a   |c");
    EXPECT_EQ(after("a|\nbb|", tab(four)), "a   |\nbb  |");
    EXPECT_EQ(after("<<ab>>\nc", tab(four)), "<<    ab>>\nc"); // the whole line
    EXPECT_EQ(after("a<<b\n\nc>>d", tab(tabs)), "\ta<<b\n\n\tc>>d");
    EXPECT_EQ(after("<<a\n>>b", tab(tabs)), "<<\ta\n>>b");
}

TEST(EditCommands, ShiftLines) {
    const auto left = [](const Text& text, const Selections& at) {
        return shift_lines(text, at, four, false);
    };
    const auto right = [](const Text& text, const Selections& at) {
        return shift_lines(text, at, four, true);
    };
    EXPECT_EQ(after("ab|c", right), "    ab|c");
    EXPECT_EQ(after("|", right), "    |");
    EXPECT_EQ(after("      ab|c", left), "  ab|c");
    EXPECT_EQ(after("  a|", left), "a|");
    EXPECT_EQ(after("\t\ta|", left), "\ta|");
    EXPECT_EQ(after("  \ta|", left), "a|");
    EXPECT_EQ(after("  |  a", left), "|a");
    EXPECT_EQ(after("a|", left), "a|");
    EXPECT_EQ(after("    a|\n    b|b|", left), "a|\nb|b|"); // each line once
}

TEST(EditCommands, ToggleLineComments) {
    const auto toggle = [](std::string_view id) {
        return [id](const Text& text, const Selections& at) {
            return toggle_comment(text, at, *language_by_id(id));
        };
    };
    EXPECT_EQ(after("  a|b", toggle("cpp")), "  // a|b");
    EXPECT_EQ(after("  // a|b", toggle("cpp")), "  a|b");
    EXPECT_EQ(after("  //a|b", toggle("cpp")), "  a|b");
    EXPECT_EQ(after("|", toggle("python")), "# |");
    EXPECT_EQ(after("<<  a\n\n    b>>", toggle("python")), "<<  # a\n\n  #   b>>");
    EXPECT_EQ(after("<<# a\nb>>", toggle("python")), "<<# # a\n# b>>"); // not all are comments
    EXPECT_EQ(after("a|", toggle("json")), "a|");
}

TEST(EditCommands, ToggleEnclosedComments) {
    const auto toggle = [](const Text& text, const Selections& at) {
        return toggle_comment(text, at, *language_by_id("html"));
    };
    EXPECT_EQ(after(" <<<a>\n<b>>>", toggle), " <<<!-- <a> -->\n<!-- <b>>> -->");
    EXPECT_EQ(after(" <!-- a| -->", toggle), " a|");
    EXPECT_EQ(after("<!--|-->", toggle), "|");
    EXPECT_EQ(after("<!-- |-->", toggle), "|");
}

TEST(EditCommands, NewLinesKeepTheIndentation) {
    const auto enter = [](std::string_view id) {
        return [id](const Text& text, const Selections& at) {
            return new_line(text, at, four, *language_by_id(id));
        };
    };
    EXPECT_EQ(after("  a|b", enter("cpp")), "  a\n  |b");
    EXPECT_EQ(after("\ta|", enter("text")), "\ta\n\t|");
    EXPECT_EQ(after(" |  a", enter("text")), " \n |  a");
    EXPECT_EQ(after("|  a", enter("text")), "\n|  a");
    EXPECT_EQ(after("  if {|", enter("cpp")), "  if {\n      |");
    EXPECT_EQ(after("  {|}", enter("cpp")), "  {\n      |\n  }");
    EXPECT_EQ(after("def a():|", enter("python")), "def a():\n    |");
    EXPECT_EQ(after("a:|", enter("cpp")), "a:\n|");
    EXPECT_EQ(after("{|", enter("text")), "{\n|");
    EXPECT_EQ(after("a<<b>>c|", enter("text")), "a\n|c\n|");
    EXPECT_EQ(after("{|}\n{|}", enter("json")), "{\n    |\n}\n{\n    |\n}");
}

} // namespace
} // namespace ord
