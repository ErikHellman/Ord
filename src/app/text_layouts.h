// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/text_buffer.h"

#include <QFont>
#include <QList>
#include <QTextLayout>

#include <compare>
#include <functional>
#include <map>
#include <memory>
#include <optional>

namespace ord {

// The unit of layout: a line, or a part of a line that is very long.
struct BlockId {
    std::size_t line = 0;
    std::size_t part = 0;
    auto operator<=>(const BlockId&) const = default;
};

// Lays out the blocks that somebody asks for, and keeps them. A column is a UTF-16 index in a
// block. A row is one visual row of a block, and all rows have the same height.
class TextLayouts {
public:
    // A longer line consists of parts, which always wrap. So a file with one line of many
    // megabytes needs no layout of the whole line.
    static constexpr std::size_t longest_line = 16'384;
    static constexpr std::size_t part_size = 8'192;

    struct Block {
        std::unique_ptr<QTextLayout> layout;
        std::uint64_t id = 0; // unique for each layout, to find its scene graph node
        std::size_t begin = 0;
        std::size_t end = 0; // without the line break
        int rows() const { return layout->lineCount(); }
    };
    // Text of an input method that is not in the document yet.
    struct Composition {
        QString text;
        std::size_t offset = 0;
        QList<QTextLayout::FormatRange> formats; // relative to its start
    };

    void setText(const Text& text);
    void edited(const Text& now, const Change& change);
    void setFont(const QFont& font, double device_pixel_ratio);
    // Lines wrap at this width, or only the very long ones do.
    void setWrap(double width, bool wrap);
    void setTabSize(int columns);
    void setComposition(Composition composition);

    const Text& text() const { return text_; }
    double rowHeight() const { return row_height_; }
    double baseline() const { return baseline_; }
    double characterWidth() const { return character_width_; }

    const Block& at(BlockId id) const;
    double height(BlockId id) const { return at(id).rows() * row_height_; }
    std::optional<BlockId> next(BlockId id) const;
    std::optional<BlockId> previous(BlockId id) const;
    BlockId last() const;
    // An offset between two parts belongs to the second one.
    BlockId blockOf(std::size_t offset) const;

    int columnOf(BlockId id, std::size_t offset) const;
    std::size_t offsetOf(BlockId id, int column) const;

    // Forgets the layouts that are far from these blocks.
    void keepNear(BlockId first, BlockId last) const;
    void clear() const { blocks_.clear(); }

private:
    std::size_t parts(std::size_t line) const;
    std::size_t partBegin(std::size_t line, std::size_t part) const;

    Text text_;
    QFont font_;
    double row_height_ = 20;
    double baseline_ = 15;
    double character_width_ = 8;
    double width_ = 0;
    bool wrap_ = false;
    int tab_size_ = 4;
    Composition composition_;

    mutable std::map<BlockId, Block> blocks_;
    mutable std::uint64_t next_id_ = 1;
};

} // namespace ord
