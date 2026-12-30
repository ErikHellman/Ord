// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/diagram/diagram.h"
#include "core/page.h"
#include "page_pictures.h"

#include <QColor>
#include <QFont>
#include <QRectF>
#include <QString>
#include <QTextLayout>

#include <array>
#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace ord {

// The fonts and colors of a page
struct PageLook {
    QString font;
    double size = 15; // in pixels
    QString code_font;
    double code_size = 13;
    bool dark = false;
    QColor paper; // below the page
    QColor text;
    QColor muted;
    QColor line;
    QColor link;
    QColor accent;
    QColor on_accent;
    QColor soft; // for marks and tasks
    QColor code_back;
    QColor head_back;
    QColor ok;
    QColor danger;
    std::array<QColor, 15> syntax; // by SyntaxKind
    bool operator==(const PageLook&) const = default;
};

// The places of what is on a page. A block gets its layout when it is needed for the first time,
// so a long page shows at once.
class PageLayout {
public:
    // A text that has one place. Its layout waits until it shows, too.
    struct Piece {
        std::shared_ptr<QTextLayout> layout;
        QPointF at;
        double height = 0;
        QString string; // with a space for each picture
        bool copied = true;
        bool scrolls = false;
    };
    struct Shape {
        QRectF rect;
        QColor fill;
        QColor border;
        double radius = 0;
        double border_width = 0;
        bool scrolls = false;
        bool check = false; // the mark in a box
    };
    struct Picture {
        QString source;
        QRectF rect;
        bool scrolls = false;
    };
    struct Block {
        std::uint64_t id = 0; // another one for each layout
        double height = 0;
        std::vector<Piece> pieces; // from top to bottom
        std::vector<Shape> shapes;
        std::vector<Picture> pictures;
        QRectF area;                      // of code or a table, where it scrolls
        double content_width = 0;         // more than the area if it scrolls
        std::optional<std::int32_t> task; // the container with the box
        QRectF task_area;
        std::shared_ptr<const Diagram> diagram; // which fits into the area at this scale
        double diagram_scale = 1;
        double card_top = 0; // the part with the white background of a mail
        double card_bottom = 0;
    };

    PageLayout(std::shared_ptr<const Page> page, PagePictures* pictures, PageLook look,
               double width, const std::set<std::int32_t>* ticked);

    const Page& page() const { return *page_; }
    std::size_t count() const { return page_->blocks.size(); }
    double width() const { return width_; }
    const Block& block(std::size_t index) { return at(index).block; }
    double height(std::size_t index) const { return heights_[index]; }
    // The layout of this piece, which can be new
    QTextLayout& text(std::size_t block, std::size_t piece);
    // The style of the text there, or null
    const PageStyle* style(std::size_t block, std::size_t piece, qsizetype offset);

    // The heights stay until the blocks have their layout again.
    void setLook(const PageLook& look);
    void forget(const QString& picture);
    void forgetBlock(std::size_t index);

private:
    struct Run {
        qsizetype begin;
        qsizetype end;
        const PageStyle* style;
    };
    struct Source { // of a piece
        std::vector<Run> runs;
    };
    struct Made {
        Block block;
        std::vector<Source> sources;
    };
    struct TextWish {
        double scale = 1;
        bool bold = false;
        bool code = false;
        double width = 0; // 0 for one line
        PageAlign align = PageAlign::Left;
        QColor color;
        double leading = 1.55;
        std::int32_t background = -1; // of a cell
    };

    std::vector<std::int32_t> chain(std::int32_t container) const;
    double gap(std::size_t index, const std::vector<std::int32_t>& now,
               const std::vector<std::int32_t>& before) const;
    double estimate(std::size_t index) const;
    Made make(std::size_t index);
    // Adds the text at this place and returns its size.
    QSizeF add_text(Made& made, const PageText& text, QPointF at, const TextWish& wish);
    std::shared_ptr<QTextLayout> lay_out(const QString& string, const Source& source,
                                         const TextWish& wish, QSizeF* size) const;
    QTextCharFormat format(const PageStyle& style, const TextWish& wish) const;
    QColor readable(std::int32_t color, bool card) const;
    // False if the text is not a diagram that Ord can draw
    bool add_diagram(Made& made, const PageBlock& block, double x, double& y, double width);
    void add_code(Made& made, const PageBlock& block, double x, double& y, double width);
    void add_table(Made& made, const PageBlock& block, double x, double& y, double width);
    void add_piece(Made& made, const QString& string, QPointF at, const TextWish& wish);
    const PageLook& look(const PageBlock& block) const { return block.card ? card_look_ : look_; }

    std::shared_ptr<const Page> page_;
    PagePictures* pictures_;
    PageLook look_;
    PageLook card_look_;
    const PageLook* now_ = &look_; // while a block is made
    bool card_ = false;
    double width_;
    const std::set<std::int32_t>* ticked_;
    std::vector<double> heights_;
    Made& at(std::size_t index); // makes it if it is not there
    std::vector<std::optional<Made>> blocks_;
    static inline std::uint64_t newest_ = 0;
};

} // namespace ord
