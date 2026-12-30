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
    folded_ = {};
    composition_ = {};
    clear();
}

void TextLayouts::edited(const Text& now, const Change& change) {
    // Keep the layouts of all other lines, so that a key press lays out one line.
    const std::size_t first = text_.line_of(change.offset);
    const std::size_t old_last = text_.line_of(change.offset + change.removed);
    folded_.edited(first, old_last,
                   static_cast<std::ptrdiff_t>(now.line_count()) -
                       static_cast<std::ptrdiff_t>(text_.line_count()));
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
    // To find a line in a large text takes much longer than to find its block.
    const auto known = blocks_.lower_bound({.line = line, .part = 0});
    if (known != blocks_.end() && known->first.line == line && known->second.parts > 0) {
        return known->second.parts;
    }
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
    block.parts = count;
    block.begin = id.part == 0 ? text_.line_start(id.line) : partBegin(id.line, id.part);
    block.end = id.part + 1 < count ? partBegin(id.line, id.part + 1) : text_.line_end(id.line);
    const QString content = QString::fromStdU16String(
        utf8::to_utf16(text_.substr(block.begin, block.end - block.begin)));
    block.colors = colorsOf(block, content);
    block.layout = std::make_unique<QTextLayout>(content, font_);
    layOut(id, block);
    return block;
}

void TextLayouts::layOut(BlockId id, Block& block) const {
    block.id = next_id_++;
    int composition = -1;
    if (!composition_.text.isEmpty() && blockOf(composition_.offset) == id) {
        composition = columnOf(id, composition_.offset);
        block.layout->setPreeditArea(composition, composition_.text);
    }
    const bool wraps = wrap_ || parts(id.line) > 1;
    QTextOption option;
    option.setWrapMode(wraps ? QTextOption::WrapAtWordBoundaryOrAnywhere : QTextOption::NoWrap);
    option.setTabStopDistance(character_width_ * tab_size_);
    block.layout->setTextOption(option);
    block.layout->setFormats(formatsOf(block, composition));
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
}

// ---------------------------------------------------------------- syntax colors

bool TextLayouts::setSyntaxColors(const SyntaxColors& colors) {
    if (colors == syntax_colors_) {
        return false;
    }
    syntax_colors_ = colors;
    clear();
    return true;
}

std::vector<TextLayouts::ColorRun> TextLayouts::colorsOf(const Block& block,
                                                         const QString& content) const {
    std::vector<ColorRun> runs;
    if (!spans_of_) {
        return runs;
    }
    const SyntaxSpans spans = spans_of_(block.begin, block.end);
    if (spans.empty()) {
        return runs;
    }
    const auto length = static_cast<int>(content.size());
    const auto bytes = static_cast<std::size_t>(length);
    const bool ascii = bytes == block.end - block.begin;
    const std::string line =
        ascii ? std::string() : text_.substr(block.begin, block.end - block.begin);
    std::size_t done = 0; // bytes and columns of the last place
    int column = 0;
    const auto column_of = [&](std::size_t offset) {
        const std::size_t place = offset - block.begin;
        column = ascii ? static_cast<int>(place)
                       : column + static_cast<int>(utf8::utf16_length(
                                      std::string_view(line).substr(done, place - done)));
        done = place;
        return std::min(column, length);
    };
    int last = 0;
    for (const SyntaxSpan& span : spans) {
        const int begin = column_of(span.begin);
        const int end = column_of(span.end);
        if (begin > last) {
            runs.push_back({.end = begin, .kind = SyntaxKind::Plain, .before = SyntaxKind::Plain});
        }
        if (end > begin) {
            runs.push_back({.end = end, .kind = span.kind, .before = span.kind});
            last = end;
        }
    }
    if (last < length) {
        runs.push_back({.end = length, .kind = SyntaxKind::Plain, .before = SyntaxKind::Plain});
    }
    return runs;
}

QList<QTextLayout::FormatRange> TextLayouts::formatsOf(const Block& block, int composition) const {
    QList<QTextLayout::FormatRange> formats;
    const auto color_of = [this](SyntaxKind kind) {
        const auto index = static_cast<std::size_t>(kind);
        return syntax_colors_.at(index < syntax_colors_.size() ? index : 0);
    };
    const auto composed = static_cast<int>(composition >= 0 ? composition_.text.size() : 0);
    int begin = 0;
    for (const ColorRun& run : block.colors) {
        QTextLayout::FormatRange range;
        range.start = begin + (begin >= composition ? composed : 0);
        range.length = run.end + (run.end >= composition ? composed : 0) - range.start;
        begin = run.end;
        if (run.kind == SyntaxKind::Plain && run.before == SyntaxKind::Plain) {
            continue; // the color of the whole node
        }
        const QColor color = color_of(run.kind);
        const QColor before = color_of(run.before);
        const auto mix = [progress = block.fading ? fade_ : 1](float from, float to) {
            return from + ((to - from) * static_cast<float>(progress));
        };
        range.format.setForeground(QColor::fromRgbF(mix(before.redF(), color.redF()),
                                                    mix(before.greenF(), color.greenF()),
                                                    mix(before.blueF(), color.blueF())));
        if (run.kind == SyntaxKind::Heading || run.kind == SyntaxKind::Strong) {
            range.format.setFontWeight(QFont::Bold);
        } else if (run.kind == SyntaxKind::Emphasis) {
            range.format.setFontItalic(true);
        }
        formats.append(range);
    }
    if (composition >= 0) {
        for (QTextLayout::FormatRange range : composition_.formats) {
            range.start += composition;
            formats.append(range);
        }
    }
    return formats;
}

bool TextLayouts::updateSyntax() {
    bool changed = false;
    for (auto& [id, block] : blocks_) {
        if (!block.layout) {
            continue;
        }
        std::vector<ColorRun> runs = colorsOf(block, block.layout->text());
        const auto same = [](const ColorRun& a, const ColorRun& b) {
            return a.end == b.end && a.kind == b.kind;
        };
        if (std::ranges::equal(runs, block.colors, same)) {
            continue;
        }
        // Cut the new runs where the old ones end, so that each has one old color.
        std::vector<ColorRun> cut;
        auto old = block.colors.begin();
        for (const ColorRun& run : runs) {
            while (old != block.colors.end() && old->end < run.end) {
                if (cut.empty() || old->end > cut.back().end) {
                    cut.push_back({.end = old->end, .kind = run.kind, .before = old->kind});
                }
                ++old;
            }
            const SyntaxKind before = old != block.colors.end() ? old->kind : SyntaxKind::Plain;
            cut.push_back({.end = run.end, .kind = run.kind, .before = before});
        }
        block.colors = std::move(cut);
        block.fading = true;
        changed = true;
    }
    return changed;
}

void TextLayouts::setFade(double progress) {
    fade_ = progress;
    for (auto& [id, block] : blocks_) {
        if (!block.fading) {
            continue;
        }
        if (progress >= 1) {
            block.fading = false;
            block.colors = colorsOf(block, block.layout->text());
        }
        block.layout->clearFormats();
        layOut(id, block);
    }
}

// ---------------------------------------------------------------- blocks

std::optional<BlockId> TextLayouts::next(BlockId id) const {
    if (id.part + 1 < parts(id.line)) {
        return BlockId{.line = id.line, .part = id.part + 1};
    }
    if (const std::size_t line = folded_.next(id.line); line < text_.line_count()) {
        return BlockId{.line = line, .part = 0};
    }
    return std::nullopt;
}

std::optional<BlockId> TextLayouts::previous(BlockId id) const {
    if (id.part > 0) {
        return BlockId{.line = id.line, .part = id.part - 1};
    }
    if (id.line > 0) {
        const std::size_t line = folded_.previous(id.line);
        return BlockId{.line = line, .part = parts(line) - 1};
    }
    return std::nullopt;
}

BlockId TextLayouts::visible(BlockId id) const {
    return folded_.hides(id.line) ? BlockId{.line = folded_.previous(id.line + 1)} : id;
}

BlockId TextLayouts::last() const {
    const std::size_t line = visible({.line = text_.line_count() - 1}).line;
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
