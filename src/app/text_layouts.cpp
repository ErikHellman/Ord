// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "text_layouts.h"

#include "core/utf8.h"

#include <QFontMetricsF>

#include <algorithm>
#include <cmath>

namespace ord {
namespace {

constexpr std::size_t kept_lines = 32; // on each side
constexpr double unlimited_width = 1e7;

} // namespace

void TextLayouts::setText(const Text& text) {
    text_ = text;
    composition_ = {};
    clear();
}

void TextLayouts::edited(const Text& now, const Change& change) {
    // Keep the layouts of all other lines, so that a key press lays out one line.
    const std::size_t first = text_.line_of(change.offset);
    const std::size_t old_last = text_.line_of(change.offset + change.removed);
    const std::size_t new_last = now.line_of(change.offset + change.inserted);
    std::map<BlockId, Block> kept;
    for (auto& [id, block] : blocks_) {
        if (id.line < first) {
            kept.emplace_hint(kept.end(), id, std::move(block));
        } else if (id.line > old_last) {
            block.begin = block.begin - change.removed + change.inserted;
            block.end = block.end - change.removed + change.inserted;
            kept.emplace_hint(kept.end(),
                              BlockId{.line = id.line - old_last + new_last, .part = id.part},
                              std::move(block));
        }
    }
    blocks_ = std::move(kept);
    text_ = now;
}

void TextLayouts::setFont(const QFont& font, double device_pixel_ratio) {
    const auto snap = [device_pixel_ratio](double value) {
        return std::round(value * device_pixel_ratio) / device_pixel_ratio;
    };
    font_ = font;
    const QFontMetricsF metrics(font_);
    const double text_height = metrics.ascent() + metrics.descent();
    row_height_ = snap(text_height * 1.3);
    baseline_ = snap(((row_height_ - text_height) / 2) + metrics.ascent());
    character_width_ = metrics.horizontalAdvance(u'0');
    clear();
}

void TextLayouts::setWrap(double width, bool wrap) {
    width = std::max(width, character_width_ * 8);
    if (width != width_ || wrap != wrap_) {
        width_ = width;
        if (wrap || wrap_) {
            clear();
        } else {
            std::erase_if(blocks_,
                          [this](const auto& entry) { return parts(entry.first.line) > 1; });
        }
        wrap_ = wrap;
    }
}

void TextLayouts::setTabSize(int columns) {
    if (columns != tab_size_) {
        tab_size_ = columns;
        clear();
    }
}

void TextLayouts::setComposition(Composition composition) {
    if (!composition_.text.isEmpty()) {
        blocks_.erase(blockOf(std::min(composition_.offset, text_.size())));
    }
    composition_ = std::move(composition);
    if (!composition_.text.isEmpty()) {
        blocks_.erase(blockOf(composition_.offset));
    }
}

std::size_t TextLayouts::parts(std::size_t line) const {
    const std::size_t length = text_.line_end(line) - text_.line_start(line);
    return length <= longest_line ? 1 : (length + part_size - 1) / part_size;
}

std::size_t TextLayouts::partBegin(std::size_t line, std::size_t part) const {
    const std::size_t start = text_.line_start(line);
    std::size_t offset = start + (part * part_size);
    const auto in_character = [&] {
        return (static_cast<unsigned char>(text_.run_at(offset).front()) & 0xC0U) == 0x80U;
    };
    for (int i = 0; i < 3 && offset > start && in_character(); ++i) {
        --offset;
    }
    return offset;
}

const TextLayouts::Block& TextLayouts::at(BlockId id) const {
    Block& block = blocks_[id];
    if (block.layout) {
        return block;
    }
    const std::size_t count = parts(id.line);
    block.id = next_id_++;
    block.begin = id.part == 0 ? text_.line_start(id.line) : partBegin(id.line, id.part);
    block.end = id.part + 1 < count ? partBegin(id.line, id.part + 1) : text_.line_end(id.line);
    block.layout =
        std::make_unique<QTextLayout>(QString::fromStdU16String(utf8::to_utf16(
                                          text_.substr(block.begin, block.end - block.begin))),
                                      font_);

    if (!composition_.text.isEmpty() && blockOf(composition_.offset) == id) {
        const int column = columnOf(id, composition_.offset);
        block.layout->setPreeditArea(column, composition_.text);
        QList<QTextLayout::FormatRange> formats = composition_.formats;
        for (QTextLayout::FormatRange& range : formats) {
            range.start += column;
        }
        block.layout->setFormats(formats);
    }

    const bool wraps = wrap_ || count > 1;
    QTextOption option;
    option.setWrapMode(wraps ? QTextOption::WrapAtWordBoundaryOrAnywhere : QTextOption::NoWrap);
    option.setTabStopDistance(character_width_ * tab_size_);
    block.layout->setTextOption(option);
    block.layout->setCacheEnabled(true);
    block.layout->beginLayout();
    for (int row = 0;; ++row) {
        QTextLine line = block.layout->createLine();
        if (!line.isValid()) {
            break;
        }
        line.setLineWidth(wraps ? width_ : unlimited_width);
        line.setPosition(QPointF(0, (row * row_height_) + baseline_ - line.ascent()));
    }
    block.layout->endLayout();
    return block;
}

std::optional<BlockId> TextLayouts::next(BlockId id) const {
    if (id.part + 1 < parts(id.line)) {
        return BlockId{.line = id.line, .part = id.part + 1};
    }
    if (id.line + 1 < text_.line_count()) {
        return BlockId{.line = id.line + 1, .part = 0};
    }
    return std::nullopt;
}

std::optional<BlockId> TextLayouts::previous(BlockId id) const {
    if (id.part > 0) {
        return BlockId{.line = id.line, .part = id.part - 1};
    }
    if (id.line > 0) {
        return BlockId{.line = id.line - 1, .part = parts(id.line - 1) - 1};
    }
    return std::nullopt;
}

BlockId TextLayouts::last() const {
    const std::size_t line = text_.line_count() - 1;
    return {.line = line, .part = parts(line) - 1};
}

BlockId TextLayouts::blockOf(std::size_t offset) const {
    const std::size_t line = text_.line_of(offset);
    const std::size_t count = parts(line);
    if (count == 1) {
        return {.line = line, .part = 0};
    }
    std::size_t part = std::min((offset - text_.line_start(line)) / part_size, count - 1);
    if (part + 1 < count && partBegin(line, part + 1) <= offset) {
        ++part;
    }
    return {.line = line, .part = part};
}

int TextLayouts::columnOf(BlockId id, std::size_t offset) const {
    const Block& block = at(id);
    const std::size_t length = std::clamp(offset, block.begin, block.end) - block.begin;
    return static_cast<int>(utf8::utf16_length(text_.substr(block.begin, length)));
}

std::size_t TextLayouts::offsetOf(BlockId id, int column) const {
    const Block& block = at(id);
    return block.begin + utf8::byte_offset(text_.substr(block.begin, block.end - block.begin),
                                           static_cast<std::size_t>(std::max(column, 0)));
}

void TextLayouts::keepNear(BlockId first, BlockId last) const {
    constexpr std::size_t kept_parts = 2;
    std::erase_if(blocks_, [&](const auto& entry) {
        const auto [line, part] = entry.first;
        return line + kept_lines < first.line || line > last.line + kept_lines ||
               (line == first.line && part + kept_parts < first.part) ||
               (line == last.line && part > last.part + kept_parts);
    });
}

} // namespace ord
