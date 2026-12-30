// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "page_layout.h"

#include "diagram_picture.h"

#include <QFontMetricsF>
#include <QGuiApplication>
#include <QTextLine>

#include <algorithm>
#include <cmath>
#include <utility>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

constexpr double top_margin = 28;
constexpr double bottom_margin = 64;
constexpr double card_padding = 24;
constexpr double code_padding = 14;
constexpr double item_indent = 26;
constexpr double quote_indent = 18;
constexpr double box = 16; // of a task
constexpr std::array heading_scales{2.0, 1.5, 1.25, 1.05, 0.95, 0.9};

QString alert_name(PageContainer::Alert alert) {
    switch (alert) {
    case PageContainer::Alert::Tip:
        return QCoreApplication::translate("Page", "Tip");
    case PageContainer::Alert::Important:
        return QCoreApplication::translate("Page", "Important");
    case PageContainer::Alert::Warning:
        return QCoreApplication::translate("Page", "Warning");
    case PageContainer::Alert::Caution:
        return QCoreApplication::translate("Page", "Caution");
    default:
        return QCoreApplication::translate("Page", "Note");
    }
}

QColor alert_color(PageContainer::Alert alert, const PageLook& look) {
    switch (alert) {
    case PageContainer::Alert::Tip:
        return look.ok;
    case PageContainer::Alert::Warning:
        return look.accent;
    case PageContainer::Alert::Caution:
        return look.danger;
    case PageContainer::Alert::Important:
        return look.syntax.at(static_cast<std::size_t>(SyntaxKind::Keyword));
    default:
        return look.syntax.at(static_cast<std::size_t>(SyntaxKind::Function));
    }
}

QString picture_label(const PageImage& image) {
    if (!image.alt.empty()) {
        return QString::fromStdString(image.alt).simplified();
    }
    const QString source = QString::fromStdString(image.source);
    return source.startsWith("data:"_L1) ? QCoreApplication::translate("Page", "Picture")
                                         : source.section(u'/', -1).section(u'?', 0, 0).left(60);
}

} // namespace

PageLayout::PageLayout(std::shared_ptr<const Page> page, PagePictures* pictures, PageLook look,
                       double width, const std::set<std::int32_t>* ticked)
    : page_(std::move(page)), pictures_(pictures), look_(std::move(look)), width_(width),
      ticked_(ticked) {
    setLook(look_);
    heights_.reserve(count());
    for (std::size_t i = 0; i < count(); ++i) {
        heights_.push_back(estimate(i));
    }
    blocks_.resize(count());
}

void PageLayout::setLook(const PageLook& look) {
    look_ = look;
    // The author of a mail chose colors for white paper.
    card_look_ = look;
    card_look_.dark = false;
    card_look_.paper = Qt::white;
    card_look_.text = QColor(0x1f, 0x1f, 0x1f);
    card_look_.muted = QColor(0x6b, 0x6b, 0x6b);
    card_look_.line = QColor(0xdd, 0xdd, 0xdd);
    card_look_.link = QColor(0x1a, 0x5f, 0xb4);
    card_look_.code_back = QColor(0xf4, 0xf4, 0xf4);
    card_look_.head_back = QColor(0xf4, 0xf4, 0xf4);
    card_look_.syntax.fill(card_look_.text);
    std::ranges::fill(blocks_, std::nullopt);
}

void PageLayout::forget(const QString& picture) {
    for (std::size_t i = 0; i < count(); ++i) {
        if (!blocks_[i]) {
            continue;
        }
        const auto shows = [&](const PageText& text) {
            return std::ranges::any_of(text.runs, [&](const PageText::Run& run) {
                return run.style.image >= 0 &&
                       (picture.isEmpty() ||
                        page_->images[static_cast<std::size_t>(run.style.image)].source ==
                            picture.toStdString());
            });
        };
        const PageBlock& block = page_->blocks[i];
        if (shows(block.text) || std::ranges::any_of(block.rows, [&](const auto& row) {
                return std::ranges::any_of(row,
                                           [&](const PageCell& cell) { return shows(cell.text); });
            })) {
            blocks_[i].reset();
        }
    }
}

void PageLayout::forgetBlock(std::size_t index) {
    blocks_[index].reset();
}

std::vector<std::int32_t> PageLayout::chain(std::int32_t container) const {
    std::vector<std::int32_t> all;
    while (container >= 0) {
        all.push_back(container);
        container = page_->containers[static_cast<std::size_t>(container)].parent;
    }
    std::ranges::reverse(all);
    return all;
}

double PageLayout::estimate(std::size_t index) const {
    const PageBlock& block = page_->blocks[index];
    const double line = look_.size * 1.55;
    if (block.kind == PageBlock::Kind::Table) {
        return static_cast<double>(block.rows.size()) * (line + 14);
    }
    if (block.kind == PageBlock::Kind::Code) {
        const auto lines = std::ranges::count(block.text.text, '\n') + 1;
        return (static_cast<double>(lines) * look_.code_size * 1.5) + (code_padding * 2) + line;
    }
    const double in_line = std::max(10.0, width_ / (look_.size * 0.5));
    return (std::ceil(static_cast<double>(block.text.text.size() + 1) / in_line) * line) +
           (block.tight ? 5 : 14);
}

const PageLayout::Block& PageLayout::block(std::size_t index) {
    std::optional<Made>& made = blocks_[index];
    if (!made) {
        const PageBlock& block = page_->blocks[index];
        now_ = &look(block);
        card_ = block.card;
        made = make(index);
        made->block.id = ++newest_;
        heights_[index] = made->block.height;
    }
    return made->block;
}

QTextLayout& PageLayout::text(std::size_t block, std::size_t piece) {
    this->block(block);
    Made& made = *blocks_[block];
    Piece& wanted = made.block.pieces[piece];
    if (wanted.layout == nullptr) { // a line of code
        now_ = &look(page_->blocks[block]);
        wanted.layout =
            lay_out(wanted.string, made.sources[piece], {.code = true, .leading = 1.5}, nullptr);
    }
    return *wanted.layout;
}

const PageStyle* PageLayout::style(std::size_t block, std::size_t piece, qsizetype offset) {
    this->block(block);
    for (const Run& run : blocks_[block]->sources[piece].runs) {
        if (offset >= run.begin && offset < run.end) {
            return run.style;
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------- text

// On a dark page black text becomes light, and the other way round.
QColor PageLayout::readable(std::int32_t color, bool card) const {
    QColor result = QColor::fromRgb(static_cast<QRgb>(color));
    if (card || !look_.dark) {
        return result;
    }
    float hue = 0;
    float saturation = 0;
    float lightness = 0;
    result.getHslF(&hue, &saturation, &lightness);
    if (lightness < 0.55F) {
        result.setHslF(std::max(hue, 0.F), saturation, std::max(0.65F, 1 - (lightness * 0.6F)));
    }
    return result;
}

QTextCharFormat PageLayout::format(const PageStyle& style, const TextWish& wish) const {
    const PageLook& look = *now_;
    const bool code = wish.code || style.code;
    QFont font(code || style.key ? look.code_font : look.font);
    if (style.family >= 0) {
        font.setFamily(
            QString::fromStdString(page_->families[static_cast<std::size_t>(style.family)]));
    }
    double size = wish.code ? look.code_size : look.size * wish.scale * double{style.scale};
    if (!wish.code && (style.code || style.key)) {
        size *= look.code_size / look.size;
    }
    if (style.script != PageStyle::Script::Normal) {
        size *= 0.75;
    }
    // A fraction of a pixel counts.
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(size))));
    font.setWeight(wish.bold || style.bold ? QFont::Bold : QFont::Normal);
    font.setItalic(style.italic);
    font.setStrikeOut(style.strike);
    font.setUnderline(style.underline || style.link >= 0);
    QTextCharFormat format;
    format.setFont(font);
    QColor color = wish.color.isValid() ? wish.color : look.text;
    if (style.syntax != SyntaxKind::Plain) {
        color = look.syntax.at(static_cast<std::size_t>(style.syntax));
    }
    if (style.color >= 0) {
        color = readable(style.color, card_);
    } else if (style.link >= 0) {
        color = look.link;
    }
    if (style.mark) {
        color = look.text;
    }
    if (const std::int32_t back = style.background >= 0 ? style.background : wish.background;
        back >= 0) { // The author chose both colors for each other.
        const bool light = QColor::fromRgb(static_cast<QRgb>(back)).lightnessF() > 0.5F;
        color = style.color >= 0 ? QColor::fromRgb(static_cast<QRgb>(style.color))
                : light          ? QColor(0x1f, 0x1f, 0x1f)
                                 : QColor(Qt::white);
    }
    format.setForeground(color);
    return format;
}

std::shared_ptr<QTextLayout> PageLayout::lay_out(const QString& string, const Source& source,
                                                 const TextWish& wish, QSizeF* size) const {
    const PageLook& look = *now_;
    QFont base(wish.code ? look.code_font : look.font);
    base.setPixelSize(std::max(
        1, static_cast<int>(std::lround(wish.code ? look.code_size : look.size * wish.scale))));
    base.setWeight(wish.bold ? QFont::Bold : QFont::Normal);
    auto layout = std::make_shared<QTextLayout>(string, base);
    QList<QTextLayout::FormatRange> formats;
    struct Above { // what makes a line higher
        qsizetype at;
        double height;
    };
    std::vector<Above> pictures;
    const double most = wish.width > 0 ? wish.width : 1e6;
    for (const Run& run : source.runs) {
        QTextLayout::FormatRange range;
        range.start = static_cast<int>(run.begin);
        range.length = static_cast<int>(run.end - run.begin);
        range.format = format(*run.style, wish);
        if (run.style->image >= 0 && string[run.begin] == QChar::Nbsp) {
            // A space that is as wide as the picture keeps the place for it.
            const PageImage& image = page_->images[static_cast<std::size_t>(run.style->image)];
            const PagePictures::Entry& entry = pictures_->get(QString::fromStdString(image.source));
            QSizeF area = entry.size;
            const double zoom = look.size / 15;
            if (image.width != 0) {
                const double width = image.width < 0 ? double{-image.width} * most : image.width;
                area = {width, image.height > 0
                                   ? image.height
                                   : width * area.height() / std::max(1.0, area.width())};
            } else if (image.height > 0) {
                area = {image.height * area.width() / std::max(1.0, area.height()), image.height};
            }
            if (image.width >= 0) {
                area *= zoom;
            }
            if (area.width() > most - 1) {
                area *= (most - 1) / area.width();
            }
            const double space = QFontMetricsF(range.format.font()).horizontalAdvance(QChar::Nbsp);
            QFont wide = range.format.font();
            wide.setLetterSpacing(QFont::AbsoluteSpacing, area.width() - space);
            wide.setUnderline(false);
            range.format.setFont(wide);
            pictures.push_back({.at = run.begin, .height = area.height()});
        }
        formats.push_back(range);
    }
    layout->setFormats(formats);
    QTextOption option;
    option.setWrapMode(wish.width > 0 ? QTextOption::WrapAtWordBoundaryOrAnywhere
                                      : QTextOption::NoWrap);
    option.setAlignment(wish.width == 0                    ? Qt::AlignLeft
                        : wish.align == PageAlign::Center  ? Qt::AlignHCenter
                        : wish.align == PageAlign::Right   ? Qt::AlignRight
                        : wish.align == PageAlign::Justify ? Qt::AlignJustify
                                                           : Qt::AlignLeft);
    option.setTabStopDistance(24); // a quarter of an inch, as lists in RTF have it
    if (wish.code) {
        option.setTabStopDistance(4 * QFontMetricsF(base).horizontalAdvance(u' '));
    }
    layout->setTextOption(option);
    layout->setCacheEnabled(true);
    layout->beginLayout();
    double y = 0;
    double widest = 0;
    for (QTextLine line = layout->createLine(); line.isValid(); line = layout->createLine()) {
        line.setLineWidth(most);
        double ascent = line.ascent();
        const double natural = ascent + line.descent();
        double height = std::round(natural * wish.leading / 1.36); // Nunito has 1.36 itself.
        double before = (height - natural) / 2;
        for (const Above& picture : pictures) {
            if (picture.at >= line.textStart() &&
                picture.at < line.textStart() + line.textLength() && picture.height > ascent) {
                height += picture.height - ascent;
                ascent = picture.height;
            }
        }
        before += ascent - line.ascent();
        line.setPosition({0, std::round(y + before)});
        y += height;
        widest = std::max(widest, line.naturalTextWidth());
    }
    layout->endLayout();
    if (size != nullptr) {
        *size = {widest, y};
    }
    return layout;
}

QSizeF PageLayout::add_text(Made& made, const PageText& text, QPointF at, const TextWish& wish) {
    QString string;
    Source source;
    for (const PageText::Run& run : text.runs) {
        const qsizetype begin = string.size();
        if (run.style.image >= 0) {
            const PageImage& image = page_->images[static_cast<std::size_t>(run.style.image)];
            const PagePictures::Entry& entry = pictures_->get(QString::fromStdString(image.source));
            string += entry.state == PagePictures::State::Ready ? QString(QChar(QChar::Nbsp))
                                                                : picture_label(image);
        } else {
            string += QString::fromUtf8(text.text.data() + run.begin,
                                        static_cast<qsizetype>(run.end - run.begin));
        }
        source.runs.push_back({.begin = begin, .end = string.size(), .style = &run.style});
    }
    string.replace(u'\n', QChar::LineSeparator);
    QSizeF size;
    const auto layout = lay_out(string, source, wish, &size);
    // What is behind the text, and the pictures
    const PageLook& look = *now_;
    for (const Run& run : source.runs) {
        const PageStyle& style = *run.style;
        const bool picture = style.image >= 0 && string[run.begin] == QChar::Nbsp;
        if (!picture && !style.code && !style.key && !style.mark && style.background < 0) {
            continue;
        }
        for (int i = 0; i < layout->lineCount(); ++i) {
            const QTextLine line = layout->lineAt(i);
            const qsizetype from = std::max<qsizetype>(run.begin, line.textStart());
            const qsizetype to = std::min<qsizetype>(run.end, line.textStart() + line.textLength());
            if (from >= to) {
                continue;
            }
            const double x1 = line.cursorToX(static_cast<int>(from));
            const double x2 = line.cursorToX(static_cast<int>(to));
            const double base = line.y() + line.ascent();
            if (picture) {
                const PageImage& image = page_->images[static_cast<std::size_t>(style.image)];
                const PagePictures::Entry& entry =
                    pictures_->get(QString::fromStdString(image.source));
                double height = (x2 - x1) * entry.size.height() / std::max(1.0, entry.size.width());
                if (image.width > 0 && image.height > 0) {
                    height = (x2 - x1) * double{image.height} / double{image.width};
                }
                made.block.pictures.push_back(
                    {.source = QString::fromStdString(image.source),
                     .rect = QRectF(std::min(x1, x2), base - height, std::abs(x2 - x1), height)
                                 .translated(at)});
                continue;
            }
            const double out = style.code || style.key ? 3 : 1;
            const double top =
                style.code || style.key ? line.y() + (line.height() * 0.06) : line.y();
            made.block.shapes.push_back(
                {.rect = QRectF(std::min(x1, x2) - out, top, std::abs(x2 - x1) + (2 * out),
                                line.height() * (style.code || style.key ? 0.9 : 1))
                             .translated(at),
                 .fill = style.mark || style.background >= 0
                             ? (style.background >= 0
                                    ? QColor::fromRgb(static_cast<QRgb>(style.background))
                                    : look.soft)
                             : look.code_back,
                 .border = style.key ? look.line : QColor(),
                 .radius = style.background >= 0 ? 0.0 : 4.0,
                 .border_width = style.key ? 1.0 : 0.0});
        }
    }
    made.block.pieces.push_back(
        {.layout = layout, .at = at, .height = size.height(), .string = string});
    made.sources.push_back(std::move(source));
    return size;
}

void PageLayout::add_piece(Made& made, const QString& string, QPointF at, const TextWish& wish) {
    static const PageStyle plain;
    QSizeF size;
    Source source{.runs = {{.begin = 0, .end = string.size(), .style = &plain}}};
    const auto layout = lay_out(string, source, wish, &size);
    if (wish.align == PageAlign::Right) { // ends at this place
        at.rx() -= size.width();
    }
    made.block.pieces.push_back(
        {.layout = layout, .at = at, .height = size.height(), .string = string, .copied = false});
    made.sources.push_back(std::move(source));
}

// ---------------------------------------------------------------- blocks

double PageLayout::gap(std::size_t index, const std::vector<std::int32_t>& now,
                       const std::vector<std::int32_t>& before) const {
    const PageBlock& block = page_->blocks[index];
    const double em = look_.size;
    if (index == 0) {
        return top_margin;
    }
    const PageBlock& last = page_->blocks[index - 1];
    if (block.card != last.card) {
        return em * 2;
    }
    if (last.kind == PageBlock::Kind::Heading) {
        return em * 0.7;
    }
    if (block.kind == PageBlock::Kind::Heading) {
        return em * (block.level <= 2 ? 1.7 : 1.4);
    }
    const bool near = block.tight && (last.tight || (!now.empty() && now.size() > before.size()));
    return std::round(em * (near ? 0.3 : 0.95));
}

PageLayout::Made PageLayout::make(std::size_t index) {
    const PageBlock& block = page_->blocks[index];
    const PageLook& look = *now_;
    const std::vector<std::int32_t> now = chain(block.container);
    const std::vector<std::int32_t> before =
        index > 0 ? chain(page_->blocks[index - 1].container) : std::vector<std::int32_t>();
    Made made;
    double y = gap(index, now, before);
    const bool card_begins = block.card && (index == 0 || !page_->blocks[index - 1].card);
    const bool card_ends = block.card && (index + 1 == count() || !page_->blocks[index + 1].card);
    const double card_top = card_begins ? y : 0;
    double x = double{block.indent} * look.size / 15;
    double width = width_;
    if (block.card) {
        x += card_padding;
        width -= 2 * card_padding;
        y += card_begins ? card_padding : 0;
    }

    // What is around it. A bar begins here, or it continues from the block before.
    struct Bar {
        double x;
        double top;
        QColor color;
    };
    std::vector<Bar> bars;
    struct Marker {
        std::int32_t container;
        double x;
    };
    std::vector<Marker> markers;
    QColor text_color;
    for (const std::int32_t container : now) {
        const PageContainer& around = page_->containers[static_cast<std::size_t>(container)];
        const bool begins = !std::ranges::contains(before, container);
        switch (around.kind) {
        case PageContainer::Kind::Item:
            x += item_indent;
            if (begins) {
                markers.push_back({.container = container, .x = x});
            }
            break;
        case PageContainer::Kind::Indent:
            x += item_indent;
            break;
        case PageContainer::Kind::Quote:
            bars.push_back({.x = x, .top = begins ? y : 0, .color = look.line});
            x += quote_indent;
            text_color = look.muted;
            break;
        case PageContainer::Kind::Alert: {
            const QColor color = alert_color(around.alert, look);
            bars.push_back({.x = x, .top = begins ? y : 0, .color = color});
            x += quote_indent;
            if (begins) {
                add_piece(made, alert_name(around.alert), {x, y},
                          {.bold = true, .width = 0, .color = color});
                y += made.block.pieces.back().height + 2;
            }
            break;
        }
        }
    }
    width = std::max(60.0, width - x + (block.card ? card_padding : 0));
    const double top = y;

    switch (block.kind) {
    case PageBlock::Kind::Rule:
        made.block.shapes.push_back({.rect = {x, y + 6, width, 2}, .fill = look.line, .radius = 1});
        y += 14;
        break;
    case PageBlock::Kind::Code:
        if (block.language != "mermaid" || !add_diagram(made, block, x, y, width)) {
            add_code(made, block, x, y, width);
        }
        break;
    case PageBlock::Kind::Table:
        add_table(made, block, x, y, width);
        break;
    default: {
        const bool heading = block.kind == PageBlock::Kind::Heading;
        const TextWish wish{
            .scale = heading ? heading_scales.at(
                                   std::min<std::size_t>(block.level, heading_scales.size()) - 1)
                             : 1,
            .bold = heading,
            .width = width,
            .align = block.align,
            .color = text_color,
            .leading = heading ? 1.4 : 1.55};
        y += add_text(made, block.text, {x, y}, wish).height();
        if (heading && block.level <= 2 && !block.card) {
            y += look.size * 0.35;
            made.block.shapes.push_back({.rect = {x, y, width, 1}, .fill = look.line});
            y += 1;
        }
    }
    }

    // The number, the point or the box of a list item, on its first line
    for (const Marker& marker : markers) {
        const PageContainer& item = page_->containers[static_cast<std::size_t>(marker.container)];
        const double line = std::round(look.size * 1.55);
        if (item.task == PageContainer::Task::None) {
            const double right = marker.x - 8;
            add_piece(made, QString::fromStdString(item.marker), {right, top},
                      {.align = PageAlign::Right, .color = look.muted});
            continue;
        }
        const bool done = (item.task == PageContainer::Task::Done) !=
                          (ticked_ != nullptr && ticked_->contains(marker.container));
        const QRectF area(marker.x - box - 6, top + std::round((line - box) / 2), box, box);
        made.block.task = marker.container;
        made.block.task_area = area;
        made.block.shapes.push_back({.rect = area,
                                     .fill = done ? look.accent : QColor(Qt::transparent),
                                     .border = done ? QColor() : look.muted,
                                     .radius = 4,
                                     .border_width = done ? 0.0 : 1.5});
        if (done) {
            made.block.shapes.push_back({.rect = area, .fill = look.on_accent, .check = true});
        }
    }
    y = std::round(y);
    for (const Bar& bar : bars) {
        made.block.shapes.push_back(
            {.rect = {bar.x, bar.top, 3, y - bar.top}, .fill = bar.color, .radius = 1.5});
    }
    if (block.card) {
        y += card_ends ? card_padding : 0;
        made.block.card_top = card_top;
        made.block.card_bottom = y;
    }
    if (index + 1 == count()) {
        y += bottom_margin;
    }
    made.block.height = y;
    return made;
}

// Each line is a piece, which gets its layout when it shows.
bool PageLayout::add_diagram(Made& made, const PageBlock& block, double x, double& y,
                             double width) {
    constexpr double most_height = 1500;
    auto diagram = read_diagram(block.text.text, diagram_measure(*now_));
    if (!diagram) {
        const std::size_t line = diagram.error().line;
        add_piece(
            made,
            line == 0
                ? QCoreApplication::translate("PageLayout", "Ord cannot draw this kind of diagram")
                : QCoreApplication::translate("PageLayout", "Line %1 of this diagram has a fault")
                      .arg(line),
            {x, y}, {.scale = 0.87, .color = line == 0 ? now_->muted : now_->danger});
        y += made.block.pieces.back().height + 4;
        return false;
    }
    const double zoom = look_.size / 15;
    const double scale =
        std::min({zoom, width / diagram->size.width, most_height / diagram->size.height});
    made.block.area = {x, y, width, std::ceil(diagram->size.height * scale)};
    made.block.content_width = 0;
    made.block.diagram = std::make_shared<const Diagram>(*std::move(diagram));
    made.block.diagram_scale = scale;
    y += made.block.area.height();
    return true;
}

void PageLayout::add_code(Made& made, const PageBlock& block, double x, double& y, double width) {
    const PageLook& look = *now_;
    QFont font(look.code_font);
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(look.code_size))));
    const QFontMetricsF metrics(font);
    static const PageStyle code{.code = true};
    const TextWish wish{.code = true, .leading = 1.5};
    QSizeF size;
    lay_out(u" "_s, {.runs = {{.begin = 0, .end = 1, .style = &code}}}, wish, &size);
    const double line_height = size.height();
    const double top = y;
    y += code_padding;
    double widest = 0;
    const std::string_view text = block.text.text;
    std::size_t at = 0;
    std::size_t run = 0;
    while (at <= text.size()) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        QString string;
        Source source;
        while (run < block.text.runs.size() && block.text.runs[run].end <= at) {
            ++run;
        }
        for (std::size_t i = run; i < block.text.runs.size() && block.text.runs[i].begin < end;
             ++i) {
            const PageText::Run& part = block.text.runs[i];
            const std::size_t from = std::max(part.begin, at);
            const std::size_t to = std::min(part.end, end);
            const qsizetype begin = string.size();
            string += QString::fromUtf8(text.data() + from, static_cast<qsizetype>(to - from));
            source.runs.push_back({.begin = begin, .end = string.size(), .style = &part.style});
        }
        if (static_cast<double>(string.size()) * metrics.maxWidth() > widest) {
            widest = std::max(widest, metrics.horizontalAdvance(string, QTextOption()));
        }
        made.block.pieces.push_back({.layout = nullptr,
                                     .at = {x + code_padding, y},
                                     .height = line_height,
                                     .string = string,
                                     .scrolls = true});
        made.sources.push_back(std::move(source));
        y += line_height;
        at = end + 1;
    }
    y += code_padding;
    made.block.area = {x, top, width, y - top};
    made.block.content_width = widest + (2 * code_padding);
    made.block.shapes.push_back({.rect = made.block.area, .fill = look.code_back, .radius = 10});
}

void PageLayout::add_table(Made& made, const PageBlock& block, double x, double& y, double width) {
    const PageLook& look = *now_;
    const double side = block.lines ? 12 : 6;
    const double above = block.lines ? 6 : 2;
    std::size_t columns = 0;
    for (const auto& row : block.rows) {
        std::size_t all = 0;
        for (const PageCell& cell : row) {
            all += cell.span;
        }
        columns = std::max(columns, all);
    }
    columns = std::min<std::size_t>(columns, 200);
    std::vector<double> least(columns, 2 * side);
    std::vector<double> best(columns, 2 * side);
    for (const auto& row : block.rows) {
        std::size_t column = 0;
        for (const PageCell& cell : row) {
            if (column >= columns) {
                break;
            }
            if (cell.span == 1 && !cell.text.empty()) {
                Made scratch;
                const double all = add_text(scratch, cell.text, {}, {}).width();
                const double word = scratch.block.pieces[0].layout->minimumWidth();
                best[column] = std::max(best[column], std::ceil(all) + (2 * side) + 1);
                least[column] =
                    std::max(least[column], std::min(std::ceil(word), 240.0) + (2 * side) + 1);
            }
            column += cell.span;
        }
    }
    const auto sum = [](const std::vector<double>& all) {
        double result = 0;
        for (const double each : all) {
            result += each;
        }
        return result;
    };
    const double all_best = sum(best);
    const double all_least = sum(least);
    std::vector<double> widths = best;
    if (all_best > width) {
        const double part =
            all_least >= width ? 0 : (width - all_least) / std::max(1.0, all_best - all_least);
        for (std::size_t i = 0; i < columns; ++i) {
            widths[i] = std::floor(least[i] + ((best[i] - least[i]) * part));
        }
    }
    const double whole = sum(widths);
    const bool scrolls = whole > width + 1;
    const double left = x + (scrolls || block.align == PageAlign::Left ? 0
                             : block.align == PageAlign::Right ? width - whole
                                                               : std::round((width - whole) / 2));
    const double top = y;
    std::vector<double> edges{y};
    for (const auto& row : block.rows) {
        double height = 0;
        double cell_x = left;
        std::size_t column = 0;
        const std::size_t first_piece = made.block.pieces.size();
        for (const PageCell& cell : row) {
            if (column >= columns) {
                break;
            }
            double cell_width = 0;
            for (std::size_t i = column; i < std::min<std::size_t>(column + cell.span, columns);
                 ++i) {
                cell_width += widths[i];
            }
            const QSizeF size = add_text(made, cell.text, {cell_x + side, y + above},
                                         {.width = std::max(10.0, cell_width - (2 * side)),
                                          .align = cell.align,
                                          .background = cell.background});
            if (cell.header || cell.background >= 0) {
                made.block.shapes.push_back(
                    {.rect = {cell_x, y, cell_width, 0},
                     .fill = cell.background >= 0
                                 ? QColor::fromRgb(static_cast<QRgb>(cell.background))
                                 : look.head_back,
                     .scrolls = scrolls});
            }
            height = std::max(height, size.height() + (2 * above));
            cell_x += cell_width;
            column += cell.span;
        }
        height = std::max(height, std::round(look.size * 1.55) + (2 * above));
        for (PageLayout::Shape& shape : made.block.shapes) { // the backgrounds of this row
            if (shape.rect.height() == 0 && shape.rect.top() == y) {
                shape.rect.setHeight(height);
            }
        }
        for (std::size_t i = first_piece; i < made.block.pieces.size(); ++i) {
            made.block.pieces[i].scrolls = scrolls;
        }
        y += height;
        edges.push_back(y);
    }
    for (Picture& picture : made.block.pictures) {
        picture.scrolls = scrolls;
    }
    if (block.lines) {
        for (const double edge : edges) {
            made.block.shapes.push_back(
                {.rect = {left, edge, whole, 1}, .fill = look.line, .scrolls = scrolls});
        }
        double edge = left;
        for (std::size_t i = 0; i <= columns; ++i) {
            made.block.shapes.push_back(
                {.rect = {edge, top, 1, y - top + 1}, .fill = look.line, .scrolls = scrolls});
            edge += i < columns ? widths[i] : 0;
        }
        y += 1;
    }
    made.block.area = {x, top, width, y - top};
    made.block.content_width = scrolls ? whole + 1 : whole;
}

} // namespace ord
