// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/syntax.h"

#include <cstdint>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ord {

// How a part of a text on a page looks
struct PageStyle {
    enum class Script : std::uint8_t { Normal, Above, Below };
    bool bold = false;
    bool italic = false;
    bool strike = false;
    bool underline = false;
    bool code = false;
    bool key = false;  // of a keyboard
    bool mark = false; // as with a marker pen
    Script script = Script::Normal;
    SyntaxKind syntax = SyntaxKind::Plain;
    float scale = 1; // of the usual size
    // 0xRRGGBB, or -1 for the usual one
    std::int32_t color = -1;
    std::int32_t background = -1;
    // Places in the lists of the page, or -1
    std::int32_t link = -1;
    std::int32_t image = -1; // The text is one U+FFFC.
    std::int32_t family = -1;
    bool operator==(const PageStyle&) const = default;
};

// Text with styles. The runs are ascending and cover all of it.
struct PageText {
    struct Run {
        std::size_t begin;
        std::size_t end;
        PageStyle style;
        bool operator==(const Run&) const = default;
    };
    std::string text;
    std::vector<Run> runs;

    bool empty() const { return text.empty(); }
    void add(std::string_view more, const PageStyle& style);
    void cut(std::size_t size); // to its first bytes
    void remove_prefix(std::size_t size);
};

enum class PageAlign : std::uint8_t { Left, Center, Right, Justify };

struct PageImage {
    std::string source;
    std::string alt;
    // In pixels at the usual size, or 0. A part of the width of the column is negative.
    float width = 0;
    float height = 0;
};

struct PageLink {
    std::string target;
    std::string title;
};

// What is around some blocks
struct PageContainer {
    enum class Kind : std::uint8_t { Quote, Alert, Item, Indent };
    enum class Alert : std::uint8_t { Note, Tip, Important, Warning, Caution };
    enum class Task : std::uint8_t { None, Open, Done };
    Kind kind = Kind::Quote;
    std::int32_t parent = -1;
    Alert alert = Alert::Note;
    Task task = Task::None;
    std::string marker;      // of an item: "•" or "3."
    std::uint16_t depth = 0; // of an item in items
};

struct PageCell {
    PageText text;
    PageAlign align = PageAlign::Left;
    bool header = false;
    std::uint16_t span = 1; // columns
    std::int32_t background = -1;
};

struct PageBlock {
    enum class Kind : std::uint8_t { Paragraph, Heading, Code, Rule, Table };
    Kind kind = Kind::Paragraph;
    std::uint8_t level = 0; // of a heading, from 1
    bool tight = false;     // close to the block before
    bool card = false;      // black on white, as the author of a mail wants it
    bool lines = true;      // a table has lines between its cells
    PageAlign align = PageAlign::Left;
    std::int32_t container = -1; // the innermost one
    std::size_t line = 0;        // in the source
    PageText text;
    std::string language; // of code
    std::string anchor;   // of a heading, for links
    std::vector<std::vector<PageCell>> rows;
    float indent = 0; // in pixels, for RTF
};

// A document for reading: what a Markdown text, a calendar, a mail or an RTF text shows
struct Page {
    std::vector<PageContainer> containers;
    std::vector<PageBlock> blocks; // Those of a container follow each other.
    std::vector<PageImage> images;
    std::vector<PageLink> links;
    std::vector<std::string> families; // of fonts
};

// Makes a page from open and closed tags, as HTML has them. It accepts them in any order.
class PageBuilder {
public:
    using Attributes = std::vector<std::pair<std::string, std::string>>;
    static std::string_view find(const Attributes& attributes, std::string_view name);

    // With the colors, sizes and layout tables that a mail sets
    explicit PageBuilder(bool styled = false);

    void set_line(std::size_t line) { line_ = line; }
    void set_card(bool card);
    void open(std::string_view tag, const Attributes& attributes = {});
    void close(std::string_view tag);
    // Several spaces and line breaks become one space, but not in code.
    void text(std::string_view text);
    void verbatim(std::string_view text);
    void image(PageImage image);
    // If the text up to here is "[!NOTE]" at the begin of a quote, the quote becomes an alert.
    void find_alert();

    Page finish();

private:
    struct Element {
        std::string tag;
        PageStyle style;
        PageAlign align = PageAlign::Left;
        std::int32_t container = -1;
        bool pre = false;
        bool hidden = false;
        int number = -1; // the next one in an ordered list
        std::uint16_t depth = 0;
        std::string language;
    };
    struct Cell {
        PageCell cell;
        std::vector<PageBlock> blocks;
    };
    struct Table {
        std::vector<std::vector<Cell>> rows;
        bool in_cell = false;
        bool plain = false; // has no lines
        bool data = false;  // surely no layout
        std::size_t line = 0;
        std::size_t element = 0;
    };

    Element& top() { return elements_.back(); }
    std::vector<PageBlock>& sink();
    PageBlock& block(); // the one that gets text
    void end_block();
    void pop();
    void pop_to(std::size_t size);
    void end_table();
    void read_styles(Element& element, const Attributes& attributes);
    std::int32_t new_container(PageContainer container);

    bool styled_;
    bool card_ = false;
    std::size_t line_ = 0;
    Page page_;
    std::vector<Element> elements_;
    std::vector<Table> tables_;
    std::optional<PageBlock> block_;
};

// Colors the code in blocks whose language Ord knows.
void color_code(Page& page, const std::stop_token& stop = {});

} // namespace ord
