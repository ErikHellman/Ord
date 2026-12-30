// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "large_view.h"

#include "scene.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLocale>
#include <QSGClipNode>
#include <QStyleHints>

#include <algorithm>
#include <cmath>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace ord {
namespace {

constexpr double tallest_canvas = 200'000;
constexpr double empty_rows_at_end = 1;
constexpr double lines_per_wheel_step = 3;
constexpr double caret_width = 2;
constexpr std::string_view cut_mark = " …"; // after a line that is longer than what shows
constexpr std::size_t most_offered_text = 1'000'000;

struct LineNode {
    QSGTransformNode* text = nullptr;
    QSGTransformNode* number = nullptr;
    std::optional<std::uint64_t> shown_number;
    bool visible = false;
};

class ViewNode : public QSGNode {
public:
    ViewNode() {
        clip.setIsRectangular(true);
        clip.setGeometry(&clip_geometry);
        for (QSGNode* node :
             {&back, static_cast<QSGNode*>(&clip), static_cast<QSGNode*>(&gutter)}) {
            node->setFlag(OwnedByParent, false);
            appendChildNode(node);
        }
        for (QSGNode* node : {&marks, static_cast<QSGNode*>(&text), &front}) {
            node->setFlag(OwnedByParent, false);
            clip.appendChildNode(node);
        }
    }

    QSGNode back;
    QSGGeometry clip_geometry{QSGGeometry::defaultAttributes_Point2D(), 4};
    QSGClipNode clip;
    QSGNode marks;
    QSGTransformNode text;
    QSGNode front;
    QSGTransformNode gutter;
    std::unordered_map<std::uint64_t, LineNode> lines;
    QColor text_color;
    QColor gutter_color;
};

} // namespace

LargeView::LargeView(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setCursor(Qt::IBeamCursor);
    setActiveFocusOnTab(true);
    connect(this, &LargeView::changed, this, &QQuickItem::update);
    wheel_glide_.setDuration(120);
    wheel_glide_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&wheel_glide_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        const double now = value.toDouble();
        scrollBy(0, now - std::exchange(wheel_done_, now));
    });
    drag_scroll_.setInterval(16);
    connect(&drag_scroll_, &QTimer::timeout, this, [this] {
        const double over = drag_point_.y() < 0          ? drag_point_.y()
                            : drag_point_.y() > height() ? drag_point_.y() - height()
                                                         : 0;
        if (over != 0) {
            scrollBy(0, over / 4);
            dragTo(drag_point_);
        }
    });
}

LargeView::~LargeView() {
    saveState();
}

void LargeView::setFile(LargeFile* file) {
    if (file == file_) {
        return;
    }
    if (file_ != nullptr) {
        saveState();
        file_->disconnect(this);
        file_->find()->disconnect(this);
    }
    file_ = file;
    entries_.clear();
    layouts_.setText({});
    if (file != nullptr) {
        connect(file, &LargeFile::grew, this, &LargeView::fileGrew);
        connect(file, &LargeFile::isNew, this, [this] {
            anchor_ = caret_ = 0;
            const bool at_end = file_->stay_at_end;
            load(0);
            if (at_end) {
                showEnd();
            }
        });
        connect(file, &LargeFile::changed, this, [this] {
            // A line whose end was not known, or the numbers
            if (!entries_.empty() && entries_.back().more) {
                reload();
            }
            updateMetrics();
            update();
            Q_EMIT placeChanged();
            Q_EMIT scrolled();
        });
        connect(file, &LargeFile::commandWanted, this, &LargeView::run);
        connect(file, &LargeFile::lineWanted, this, [this](quint64 begin) {
            setCaret(begin);
            showOffset(begin, true);
        });
        connect(file->find(), &LargeFind::matchesChanged, this, &LargeView::matchesChanged);
        connect(file->find(), &LargeFind::filterChanged, this, [this] {
            if (!ready() || std::exchange(filtered_, filters()) == filters()) {
                return;
            }
            // The caret stays on the screen, or else the first line.
            const Entry* line = entryOf(caret_);
            const auto place =
                line != nullptr ? static_cast<std::size_t>(line - entries_.data()) : 0;
            const bool caret =
                entries_.empty() || (line != nullptr && caret_ <= line->end && place >= top_.line &&
                                     std::cmp_less(place - top_.line, screenRows()));
            load(lineNear(caret ? caret_ : topLine()));
            if (caret) {
                moveTop(-std::floor(height() / layouts_.rowHeight() / 2) * layouts_.rowHeight());
                scrollChanged();
            }
        });
        connect(file->find(), &LargeFind::matchShown, this, [this](const Match& match) {
            anchor_ = match.begin;
            setCaret(match.end, true);
            showOffset(match.begin, true);
        });
        filtered_ = filters();
        anchor_ = file->state.anchor;
        caret_ = file->state.caret;
        scroll_x_ = file->state.scroll_x;
        restoreState();
    }
    Q_EMIT fileChanged();
    Q_EMIT placeChanged();
}

void LargeView::saveState() const {
    if (file_ != nullptr && !entries_.empty()) {
        file_->state = {.top = topLine(),
                        .hidden = hidden_,
                        .scroll_x = scroll_x_,
                        .anchor = anchor_,
                        .caret = caret_};
    }
}

void LargeView::restoreState() {
    if (!ready()) {
        return;
    }
    const LargeFile::State state = file_->state;
    if (file_->stay_at_end) {
        showEnd();
    } else {
        load(lineNear(state.top));
        moveTop(state.hidden);
        scrollChanged();
    }
}

void LargeView::componentComplete() {
    QQuickItem::componentComplete();
    started_ = true;
    updateMetrics();
    restoreState();
}

// ---------------------------------------------------------------- lines

std::optional<std::uint64_t> LargeView::lineAfter(std::uint64_t begin) const {
    if (!filters()) {
        return file_->text()->line(begin).next;
    }
    const auto& lines = file_->find()->lines();
    const auto after = std::ranges::upper_bound(lines, begin);
    return after != lines.end() ? std::optional(*after) : std::nullopt;
}

std::optional<std::uint64_t> LargeView::lineBefore(std::uint64_t begin) const {
    if (!filters()) {
        return file_->text()->line_before(begin);
    }
    const auto& lines = file_->find()->lines();
    const auto at = std::ranges::lower_bound(lines, begin);
    return at != lines.begin() ? std::optional(*std::prev(at)) : std::nullopt;
}

std::uint64_t LargeView::lineNear(std::uint64_t offset) const {
    const std::uint64_t line = file_->text()->line_start(offset);
    if (!filters()) {
        return line;
    }
    const auto& lines = file_->find()->lines();
    const auto at = std::ranges::lower_bound(lines, line);
    return at != lines.end() ? *at : lines.empty() ? 0 : lines.back();
}

int LargeView::screenRows() const {
    return static_cast<int>(height() / layouts_.rowHeight()) + 2;
}

void LargeView::load(std::uint64_t begin) {
    if (!ready()) {
        return;
    }
    const LargeText& text = *file_->text();
    entries_.clear();
    std::string content;
    if (!filters() || !file_->find()->lines().empty()) {
        std::uint64_t first = begin;
        int before = 0;
        for (; before < screenRows(); ++before) {
            const auto previous = lineBefore(first);
            if (!previous) {
                break;
            }
            first = *previous;
        }
        const int count = before + (screenRows() * 3);
        for (std::optional<std::uint64_t> line = first;
             line && std::cmp_less(entries_.size(), count);) {
            LargeText::Line shown = text.line(*line);
            if (!entries_.empty()) {
                content += '\n';
            }
            entries_.push_back({.begin = *line,
                                .text = content.size(),
                                .size = shown.text.size(),
                                .end = shown.next.value_or(text.size()),
                                .more = shown.cut && !shown.next && text.counted() < text.size()});
            content += shown.text;
            if (shown.cut) {
                content += cut_mark;
            }
            line = filters() ? lineAfter(*line) : shown.next;
        }
        top_ = {.line = static_cast<std::size_t>(before)};
    } else {
        top_ = {};
    }
    layouts_.setText(Text(content));
    hidden_ = 0;
    canvas_ = 0;
    updateMetrics();
    moveTop(0);
    scrollChanged();
}

void LargeView::reload() {
    if (!entries_.empty()) {
        const double hidden = hidden_;
        load(lineNear(topLine()));
        moveTop(hidden);
        scrollChanged();
    } else if (ready()) {
        load(lineNear(caret_));
    }
}

std::uint64_t LargeView::topLine() const {
    return entries_.empty() ? 0 : entries_[top_.line].begin;
}

const LargeView::Entry* LargeView::entryOf(std::uint64_t offset) const {
    const auto after = std::ranges::upper_bound(entries_, offset, {}, &Entry::begin);
    return after != entries_.begin() ? &*std::prev(after) : nullptr;
}

std::uint64_t LargeView::offsetOf(std::size_t text) const {
    const auto after = std::ranges::upper_bound(entries_, text, {}, &Entry::text);
    if (after == entries_.begin()) {
        return 0;
    }
    const Entry& entry = *std::prev(after);
    return entry.begin + std::min(text - entry.text, entry.size);
}

std::size_t LargeView::textOf(std::uint64_t offset) const {
    const Entry* entry = entryOf(offset);
    if (entry == nullptr) {
        return 0;
    }
    const std::uint64_t inside = offset - entry->begin;
    // Behind the line break of the last line that is loaded
    if (entry == &entries_.back() && offset >= entry->end && entry->end > entry->begin) {
        return layouts_.text().size();
    }
    return entry->text + static_cast<std::size_t>(std::min<std::uint64_t>(inside, entry->size));
}

// ---------------------------------------------------------------- scroll

void LargeView::moveTop(double dy) {
    if (entries_.empty()) {
        return;
    }
    hidden_ += dy;
    const auto up = [this] {
        while (hidden_ < 0) {
            if (top_.line == 0) {
                const std::uint64_t first = entries_.front().begin;
                if (!lineBefore(first)) {
                    hidden_ = std::max(hidden_, -top_inset_);
                    return;
                }
                const double hidden = hidden_;
                load(first);
                hidden_ = hidden;
                if (top_.line == 0) {
                    return;
                }
            }
            --top_.line;
            hidden_ += layouts_.height(top_);
            canvas_ -= layouts_.height(top_);
        }
    };
    up();
    while (hidden_ >= layouts_.height(top_)) {
        if (top_.line + 1 == entries_.size()) {
            const std::uint64_t last = entries_.back().begin;
            if (!lineAfter(last)) {
                break;
            }
            const double hidden = hidden_;
            load(last);
            hidden_ = hidden;
            if (top_.line + 1 == entries_.size()) {
                break;
            }
        }
        hidden_ -= layouts_.height(top_);
        canvas_ += layouts_.height(top_);
        ++top_.line;
    }
    // The lines on the screen must be there.
    if (std::cmp_less(entries_.size() - top_.line, screenRows()) &&
        lineAfter(entries_.back().begin)) {
        const double hidden = hidden_;
        load(topLine());
        hidden_ = hidden;
    }
    double bottom = -hidden_;
    std::size_t line = top_.line;
    for (; line < entries_.size() && bottom < height(); ++line) {
        bottom += layouts_.height({.line = line});
    }
    if (line == entries_.size()) {
        const double end = bottom + (empty_rows_at_end * layouts_.rowHeight()) + bottom_inset_;
        if (end < height()) {
            hidden_ -= height() - end;
            up();
        }
    }
}

bool LargeView::atEnd() const {
    if (entries_.empty() || lineAfter(entries_.back().begin)) {
        return entries_.empty();
    }
    double bottom = -hidden_;
    for (std::size_t line = top_.line; line < entries_.size(); ++line) {
        bottom += layouts_.height({.line = line});
        if (bottom > height()) {
            return false;
        }
    }
    return true;
}

void LargeView::showEnd() {
    if (!ready()) {
        return;
    }
    load(lineNear(file_->text()->size()));
    moveTop(layouts_.height(top_));
    scrollChanged();
}

void LargeView::scrollBy(double dx, double dy) {
    const std::tuple before(scroll_x_, hidden_, topLine());
    scroll_x_ = wrap_ ? 0 : std::max(0.0, scroll_x_ + dx);
    moveTop(dy);
    if (before != std::tuple(scroll_x_, hidden_, topLine())) {
        scrollChanged();
    }
}

void LargeView::scrollChanged() {
    if (file_ != nullptr) {
        file_->stay_at_end = atEnd();
    }
    update();
    Q_EMIT scrolled();
}

double LargeView::scrollPosition() const {
    if (entries_.empty()) {
        return 0;
    }
    const Entry& entry = entries_[top_.line];
    const double inside = std::max(0.0, hidden_) / layouts_.height(top_);
    if (filters()) {
        const auto& lines = file_->find()->lines();
        const auto index = std::ranges::lower_bound(lines, entry.begin) - lines.begin();
        return (static_cast<double>(index) + inside) / static_cast<double>(lines.size());
    }
    return (static_cast<double>(entry.begin) +
            (inside * static_cast<double>(entry.end - entry.begin))) /
           static_cast<double>(std::max<std::uint64_t>(file_->text()->size(), 1));
}

double LargeView::visiblePart() const {
    if (entries_.empty()) {
        return 1;
    }
    const double rows = height() / layouts_.rowHeight();
    if (filters()) {
        return rows / static_cast<double>(file_->find()->lines().size());
    }
    return rows / std::max(1.0, file_->estimatedLines());
}

void LargeView::scrollToPart(double position) {
    if (!ready()) {
        return;
    }
    Q_EMIT scrolledByUser();
    wheel_glide_.stop();
    position = std::clamp(position, 0.0, 1.0);
    if (filters()) {
        const auto& lines = file_->find()->lines();
        if (lines.empty()) {
            return;
        }
        const double line = position * static_cast<double>(lines.size());
        const std::size_t index = std::min(static_cast<std::size_t>(line), lines.size() - 1);
        load(lines[index]);
        moveTop((line - static_cast<double>(index)) * layouts_.height(top_));
    } else {
        const auto offset =
            static_cast<std::uint64_t>(position * static_cast<double>(file_->text()->size()));
        load(lineNear(offset));
        const Entry& entry = entries_[top_.line];
        const double size =
            static_cast<double>(std::max<std::uint64_t>(entry.end - entry.begin, 1));
        moveTop(static_cast<double>(offset - std::min(offset, entry.begin)) / size *
                layouts_.height(top_));
    }
    scrollChanged();
}

void LargeView::showOffset(std::uint64_t offset, bool middle) {
    if (!ready()) {
        return;
    }
    const std::uint64_t line = lineNear(offset);
    const Entry* entry = entryOf(line);
    if (entry == nullptr || entry->begin != line) {
        load(line);
        entry = entryOf(line);
        if (entry == nullptr) {
            return;
        }
        middle = true;
    }
    const auto index = static_cast<std::size_t>(entry - entries_.data());
    const auto row_of = [&](BlockId id) {
        const QTextLine row =
            layouts_.at(id).layout->lineForTextPosition(layouts_.columnOf(id, textOf(offset)));
        return row.isValid() ? row.lineNumber() : 0;
    };
    const double row = layouts_.rowHeight();
    double top = -hidden_;
    if (index >= top_.line) {
        for (std::size_t i = top_.line; i < index && top < 2 * height(); ++i) {
            top += layouts_.height({.line = i});
        }
    } else {
        for (std::size_t i = top_.line; i > index && top > -2 * height(); --i) {
            top -= layouts_.height({.line = i - 1});
        }
    }
    top += row_of({.line = index}) * row;
    const double lowest = std::max(row, height() - bottom_inset_);
    if (top < top_inset_ || top + row > lowest) {
        const double wanted = middle             ? std::floor(height() / row / 2) * row
                              : top < top_inset_ ? top_inset_
                                                 : lowest - row;
        moveTop(top - wanted);
    }
    if (!wrap_ && !entries_.empty()) {
        const BlockId id{.line = static_cast<std::size_t>(entryOf(line) - entries_.data())};
        const double x =
            layouts_.at(id).layout->lineAt(0).cursorToX(layouts_.columnOf(id, textOf(offset)));
        const double room = std::max(40.0, width() - gutter_width_ - 40);
        if (x < scroll_x_ + 10 || x > scroll_x_ + room) {
            scroll_x_ = x < room ? 0 : x - (room / 2);
        }
    }
    scrollChanged();
}

void LargeView::fileGrew() {
    if (!ready()) {
        return;
    }
    if (file_->stay_at_end) {
        showEnd();
    } else if (entries_.empty() || entries_.back().end + 1 >= file_->text()->size() ||
               !lineAfter(entries_.back().begin) ||
               std::cmp_less(entries_.size() - top_.line, 2 * screenRows())) {
        reload();
    } else {
        Q_EMIT scrolled();
    }
}

void LargeView::matchesChanged() {
    if (ready() && filters() &&
        (entries_.empty() || std::cmp_less(entries_.size() - top_.line, 2 * screenRows()))) {
        file_->stay_at_end && !entries_.empty() ? showEnd() : reload();
    }
    update();
}

// ---------------------------------------------------------------- looks

void LargeView::setFont(const QFont& font) {
    if (font != font_) {
        font_ = font;
        updateMetrics();
        reload();
        Q_EMIT changed();
    }
}

void LargeView::setWrap(bool wrap) {
    if (wrap != wrap_) {
        wrap_ = wrap;
        scroll_x_ = 0;
        hidden_ = 0;
        updateWidths();
        moveTop(0);
        Q_EMIT changed();
        scrollChanged();
    }
}

void LargeView::setLineNumbers(bool shown) {
    if (shown != line_numbers_) {
        line_numbers_ = shown;
        updateWidths();
        Q_EMIT changed();
    }
}

void LargeView::setTopInset(double inset) {
    const double before = std::exchange(top_inset_, inset);
    if (before != inset) {
        if (hidden_ <= 0 && top_.line == 0) {
            hidden_ = -inset;
            moveTop(0);
        }
        Q_EMIT changed();
        scrollChanged();
    }
}

void LargeView::updateMetrics() {
    if (!started_) {
        return;
    }
    layouts_.setFont(font_, window() != nullptr ? window()->effectiveDevicePixelRatio() : 1);
    updateWidths();
}

void LargeView::updateWidths() {
    if (!started_) {
        return;
    }
    digits_ = 0;
    if (line_numbers_ && file_ != nullptr) {
        const auto lines = static_cast<qulonglong>(std::max(1.0, file_->estimatedLines()));
        digits_ = static_cast<int>(std::max<qsizetype>(3, QString::number(lines).size()));
    }
    gutter_width_ = digits_ > 0 ? (digits_ + 3) * layouts_.characterWidth() : 14;
    layouts_.setWrap(std::max(50.0, width() - gutter_width_ - 10), wrap_);
}

void LargeView::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    if (now.size() == before.size() || !started_ || file_ == nullptr) {
        return;
    }
    updateWidths();
    if (entries_.empty()) {
        restoreState();
    } else if (file_->stay_at_end) {
        showEnd();
    } else if (now.height() > before.height()) {
        reload();
    } else {
        moveTop(0);
        scrollChanged();
    }
}

QString LargeView::place() const {
    if (file_ == nullptr) {
        return {};
    }
    const std::uint64_t line = file_->text()->line_start(caret_);
    const auto number = file_->text()->number_of(line);
    if (!number) {
        return tr("%1 %").arg(caret_ * 100 / std::max<std::uint64_t>(1, file_->text()->size()));
    }
    const std::string before = file_->text()->read(
        line,
        static_cast<std::size_t>(std::min<std::uint64_t>(caret_ - line, LargeText::longest_line)));
    return tr("Ln %1, Col %2")
        .arg(QLocale().toString(qulonglong{*number + 1}),
             QString::number(QString::fromUtf8(before).size() + 1));
}

QStringList LargeView::shownLines() const {
    QStringList result;
    double y = -hidden_;
    for (std::size_t line = top_.line; line < entries_.size() && y < height(); ++line) {
        result.push_back(layouts_.at({.line = line}).layout->text());
        y += layouts_.height({.line = line});
    }
    return result;
}

qsizetype LargeView::spokenPlace() const {
    if (entries_.empty()) {
        return 0;
    }
    const BlockId here = layouts_.blockOf(textOf(caret_));
    qsizetype place = 0;
    for (std::size_t line = top_.line; line < here.line; ++line) {
        place += layouts_.at({.line = line}).layout->text().size() + 1;
    }
    return here.line < top_.line ? 0 : place + layouts_.columnOf(here, textOf(caret_));
}

QString LargeView::caretLine() const {
    return entries_.empty() ? QString()
                            : layouts_.at(layouts_.blockOf(textOf(caret_))).layout->text();
}

QSGNode* LargeView::updatePaintNode(QSGNode* old, UpdatePaintNodeData* /*data*/) {
    auto* root = static_cast<ViewNode*>(old);
    if (root == nullptr) {
        root = new ViewNode;
    }
    scene::remove_children(&root->back);
    scene::remove_children(&root->marks);
    scene::remove_children(&root->front);
    const auto forget = [](LineNode& node) {
        delete node.text;
        delete node.number;
    };
    if (root->text_color != text_color_ || root->gutter_color != gutter_color_) {
        root->text_color = text_color_;
        root->gutter_color = gutter_color_;
        for (auto& [id, node] : root->lines) {
            forget(node);
        }
        root->lines.clear();
    }
    for (auto& [id, node] : root->lines) {
        node.visible = false;
    }
    if (std::abs(canvas_) > tallest_canvas) {
        canvas_ = 0;
    }
    const double ratio = window()->effectiveDevicePixelRatio();
    const auto snap = [ratio](double value) { return std::round(value * ratio) / ratio; };
    const double left = gutter_width_ - snap(scroll_x_);
    const double scroll = snap(canvas_ + hidden_);
    const double row_height = layouts_.rowHeight();
    scene::place(&root->text, left, -scroll);
    scene::place(&root->gutter, 0, -scroll);
    const QRectF area(gutter_width_, 0, std::max(0.0, width() - gutter_width_), height());
    if (root->clip.clipRect() != area) {
        root->clip.setClipRect(area);
        QSGGeometry::updateRectGeometry(&root->clip_geometry, area);
        root->clip.markDirty(QSGNode::DirtyGeometry);
    }
    double y = canvas_;
    const std::uint64_t from = std::min(anchor_, caret_);
    const std::uint64_t to = std::max(anchor_, caret_);
    for (std::size_t i = top_.line; i < entries_.size() && y - scroll < height(); ++i) {
        const Entry& entry = entries_[i];
        const BlockId id{.line = i};
        const TextLayouts::Block& block = layouts_.at(id);
        const double top = y - scroll;
        const double tall = block.rows() * row_height;
        const bool has_caret = caret_ >= entry.begin &&
                               (caret_ < entry.end ||
                                (entry.end == file_->text()->size() && i + 1 == entries_.size()));

        LineNode& node = root->lines[block.id];
        node.visible = true;
        if (node.text == nullptr) {
            node.text = scene::text_node(window(), block.layout.get(), text_color_);
            root->text.appendChildNode(node.text);
        }
        scene::place(node.text, 0, y);
        if (digits_ > 0 && !entry.number) {
            // The line before it is near, so the file is not read for each line.
            entry.number = !filters() && i > 0 && entries_[i - 1].number
                               ? std::optional(*entries_[i - 1].number + 1)
                               : file_->text()->number_of(entry.begin);
        }
        const std::optional<std::uint64_t> number = digits_ > 0 ? entry.number : std::nullopt;
        if (node.number != nullptr && node.shown_number != number) {
            delete node.number;
            node.number = nullptr;
        }
        if (number) {
            if (node.number == nullptr) {
                QTextLayout layout(QString::number(*number + 1), font_);
                layout.beginLayout();
                QTextLine line = layout.createLine();
                line.setLineWidth(gutter_width_);
                line.setPosition(QPointF(0, layouts_.baseline() - line.ascent()));
                layout.endLayout();
                node.number = scene::text_node(window(), &layout, gutter_color_);
                node.shown_number = number;
                root->gutter.appendChildNode(node.number);
            }
            const auto free =
                static_cast<double>(digits_ + 1 - QString::number(*number + 1).size());
            scene::place(node.number, free * layouts_.characterWidth(), y);
        }

        if (has_caret && from == to && current_line_color_.alpha() > 0) {
            scene::add_rectangle(window(), &root->back, {0, top, width(), tall},
                                 current_line_color_);
        }
        // Calls `draw` with the rectangle of each row that has a part of these bytes.
        const auto for_rows = [&](std::uint64_t begin, std::uint64_t end, bool line_break,
                                  const auto& draw) {
            const auto column = [&](std::uint64_t offset) {
                const std::uint64_t inside = offset - std::min(offset, entry.begin);
                return layouts_.columnOf(
                    id, entry.text +
                            static_cast<std::size_t>(std::min<std::uint64_t>(inside, entry.size)));
            };
            const int first = column(begin);
            const int last = column(end);
            for (int row = 0; row < block.rows(); ++row) {
                const QTextLine line = block.layout->lineAt(row);
                const int start = line.textStart();
                const int stop = start + line.textLength();
                const bool last_row = row + 1 == block.rows();
                const bool with_break = line_break && last_row;
                if (last < start || first > stop || (first == stop && !last_row) ||
                    (last == start && first < last)) {
                    continue;
                }
                const double x = first <= start ? 0 : line.cursorToX(first);
                const double right =
                    line.cursorToX(std::min(last, stop)) + (with_break ? row_height * 0.3 : 0);
                draw(QRectF(snap(left + x), top + (row * row_height), right - x, row_height));
            }
        };
        if (from < to && from < std::max(entry.end, entry.begin + 1) && to > entry.begin) {
            for_rows(from, to, to >= entry.end && entry.end > entry.begin + entry.size,
                     [&](const QRectF& rect) {
                         if (rect.width() > 0) {
                             scene::add_rectangle(window(), &root->marks, rect, selection_color_);
                         }
                     });
        }
        const std::vector<Match>& matches = file_->find()->matches();
        const std::uint64_t shown_end = entry.begin + entry.size;
        for (auto match = std::ranges::lower_bound(matches, entry.begin, {}, &Match::begin);
             match != matches.end() && match->begin <= shown_end && match->begin < entry.end;
             ++match) {
            const bool current =
                file_->find()->current() == static_cast<std::size_t>(match - matches.begin());
            for_rows(match->begin, match->end, false, [&](QRectF rect) {
                rect.setWidth(std::max(rect.width(), 2.0));
                if (!current) {
                    scene::add_rectangle(window(), &root->marks, rect, match_color_);
                    return;
                }
                scene::add_rectangle(window(), &root->marks, rect.adjusted(-1.5, 0, 1.5, 0),
                                     match_border_color_);
                scene::add_rectangle(window(), &root->marks, rect.adjusted(0, 1.5, 0, -1.5),
                                     selection_color_);
            });
        }
        if (has_caret && hasActiveFocus()) {
            const std::uint64_t at = std::min(caret_, shown_end);
            for_rows(at, at, false, [&](const QRectF& rect) {
                if (root->front.childCount() == 0) {
                    scene::add_rectangle(window(), &root->front,
                                         {rect.left() - 1, rect.top(), caret_width, row_height},
                                         caret_color_);
                }
            });
        }
        y += tall;
    }
    std::erase_if(root->lines, [&](auto& each) {
        if (!each.second.visible) {
            forget(each.second);
            return true;
        }
        return false;
    });
    if (!entries_.empty()) {
        layouts_.keepNear(top_,
                          {.line = std::min(entries_.size() - 1,
                                            top_.line + static_cast<std::size_t>(screenRows()))});
    }
    return root;
}

// ---------------------------------------------------------------- caret

void LargeView::setCaret(std::uint64_t offset, bool select) {
    caret_ = std::min(offset, file_->text()->size());
    if (!select) {
        anchor_ = caret_;
    }
    wanted_x_ = -1;
    const std::uint64_t size = std::max(anchor_, caret_) - std::min(anchor_, caret_);
    const std::string selected =
        size > 0 && size < 1000
            ? file_->text()->read(std::min(anchor_, caret_), static_cast<std::size_t>(size))
            : std::string();
    file_->setSelected(QString::fromStdString(selected));
    update();
    Q_EMIT placeChanged();
}

std::size_t LargeView::textAt(QPointF point) const {
    double y = -hidden_;
    for (std::size_t i = top_.line; i < entries_.size(); ++i) {
        const TextLayouts::Block& block = layouts_.at({.line = i});
        const double tall = block.rows() * layouts_.rowHeight();
        if (point.y() < y + tall || i + 1 == entries_.size()) {
            const int row =
                std::clamp(static_cast<int>(std::floor((point.y() - y) / layouts_.rowHeight())), 0,
                           block.rows() - 1);
            const QTextLine line = block.layout->lineAt(row);
            int column = line.xToCursor(point.x() - gutter_width_ + scroll_x_);
            if (row + 1 < block.rows() && column == line.textStart() + line.textLength()) {
                column = block.layout->previousCursorPosition(column); // stays in the row
            }
            return layouts_.offsetOf({.line = i}, column);
        }
        y += tall;
    }
    return 0;
}

LargeView::Range LargeView::unitAt(std::size_t text, Unit unit) const {
    if (entries_.empty()) {
        return {.begin = 0, .end = 0};
    }
    const std::uint64_t offset = offsetOf(text);
    if (unit == Unit::Character) {
        return {.begin = offset, .end = offset};
    }
    if (unit == Unit::Line) {
        const Entry* entry = entryOf(offset);
        return {.begin = entry->begin, .end = entry->end};
    }
    const BlockId id = layouts_.blockOf(text);
    const QTextLayout& layout = *layouts_.at(id).layout;
    const int column = layouts_.columnOf(id, text);
    const int begin = layout.previousCursorPosition(
        std::min(column + 1, static_cast<int>(layout.text().size())), QTextLayout::SkipWords);
    int end = layout.nextCursorPosition(begin, QTextLayout::SkipWords);
    while (end > begin + 1 && layout.text().at(end - 1).isSpace()) {
        --end;
    }
    return {.begin = offsetOf(layouts_.offsetOf(id, begin)),
            .end = offsetOf(layouts_.offsetOf(id, end))};
}

std::uint64_t LargeView::stepped(bool forward, bool word) const {
    const Entry* entry = entryOf(caret_);
    if (entry == nullptr) {
        return caret_;
    }
    const BlockId id{.line = static_cast<std::size_t>(entry - entries_.data())};
    const std::size_t text = textOf(caret_);
    const int column = layouts_.columnOf(id, text);
    const QTextLayout& layout = *layouts_.at(id).layout;
    const auto mode = word ? QTextLayout::SkipWords : QTextLayout::SkipCharacters;
    if (forward) {
        return text >= entry->text + entry->size
                   ? entry->end
                   : offsetOf(layouts_.offsetOf(id, layout.nextCursorPosition(column, mode)));
    }
    if (column == 0) {
        const auto before = file_->text()->line_before(entry->begin);
        return before ? *before + file_->text()->line(*before).text.size() : 0;
    }
    return offsetOf(layouts_.offsetOf(id, layout.previousCursorPosition(column, mode)));
}

void LargeView::moveRows(int rows, bool select) {
    showOffset(caret_, false);
    const Entry* entry = entryOf(caret_);
    if (entry == nullptr) {
        return;
    }
    BlockId id{.line = static_cast<std::size_t>(entry - entries_.data())};
    const int column = layouts_.columnOf(id, textOf(caret_));
    const QTextLine line = layouts_.at(id).layout->lineForTextPosition(column);
    double x = wanted_x_;
    if (x < 0) {
        x = line.isValid() ? line.cursorToX(column) : 0;
    }
    int row = (line.isValid() ? line.lineNumber() : 0) + rows;
    while (row < 0 && id.line > 0) {
        --id.line;
        row += layouts_.at(id).rows();
    }
    while (row >= layouts_.at(id).rows() && id.line + 1 < entries_.size()) {
        row -= layouts_.at(id).rows();
        ++id.line;
    }
    const TextLayouts::Block& block = layouts_.at(id);
    std::uint64_t offset = 0;
    if (row < 0) {
        offset = entries_.front().begin;
    } else if (row >= block.rows()) {
        offset = entries_.back().begin + entries_.back().size;
    } else {
        offset = offsetOf(layouts_.offsetOf(id, block.layout->lineAt(row).xToCursor(x)));
    }
    setCaret(offset, select);
    showOffset(offset, false);
    wanted_x_ = x;
}

void LargeView::keyPressEvent(QKeyEvent* event) {
    if (!ready()) {
        event->ignore();
        return;
    }
    const bool select = event->modifiers().testFlag(Qt::ShiftModifier);
    const bool control = event->modifiers().testFlag(Qt::ControlModifier);
    const int page = std::max(1, screenRows() - 4);
    const auto go = [&](std::uint64_t offset) {
        setCaret(offset, select);
        showOffset(offset, false);
    };
    Q_EMIT scrolledByUser();
    wheel_glide_.stop();
    switch (event->key()) {
    case Qt::Key_Up:
        control ? scrollBy(0, -layouts_.rowHeight()) : moveRows(-1, select);
        break;
    case Qt::Key_Down:
        control ? scrollBy(0, layouts_.rowHeight()) : moveRows(1, select);
        break;
    case Qt::Key_PageUp:
        moveRows(-page, select);
        break;
    case Qt::Key_PageDown:
        moveRows(page, select);
        break;
    case Qt::Key_Left:
    case Qt::Key_Right: {
        const bool forward = event->key() == Qt::Key_Right;
        showOffset(caret_, false);
        go(!select && anchor_ != caret_
               ? (forward ? std::max(anchor_, caret_) : std::min(anchor_, caret_))
               : stepped(forward, control));
        break;
    }
    case Qt::Key_Home:
        go(control ? 0 : file_->text()->line_start(caret_));
        break;
    case Qt::Key_End:
        if (control) {
            setCaret(file_->text()->size(), select);
            showEnd();
        } else {
            const std::uint64_t line = file_->text()->line_start(caret_);
            go(line + file_->text()->line(line).text.size());
        }
        break;
    default:
        event->ignore();
    }
}

// ---------------------------------------------------------------- mouse

void LargeView::mousePressEvent(QMouseEvent* event) {
    forceActiveFocus(Qt::MouseFocusReason);
    if (!ready()) {
        return;
    }
    const std::size_t text = textAt(event->position());
    if (event->button() == Qt::RightButton) {
        const std::uint64_t offset = offsetOf(text);
        if (offset < std::min(anchor_, caret_) || offset > std::max(anchor_, caret_)) {
            setCaret(offset);
        }
        Q_EMIT menuWanted(event->position());
        return;
    }
    const auto interval =
        static_cast<qulonglong>(QGuiApplication::styleHints()->mouseDoubleClickInterval());
    const bool triple = event->timestamp() - last_double_click_time_ < interval &&
                        (event->position() - last_double_click_).manhattanLength() < 6;
    drag_unit_ = triple || event->position().x() < gutter_width_ ? Unit::Line : Unit::Character;
    drag_origin_ = unitAt(text, drag_unit_);
    if (event->modifiers().testFlag(Qt::ShiftModifier)) {
        drag_origin_ = Range{.begin = anchor_, .end = anchor_};
    }
    setKeepMouseGrab(true);
    drag_point_ = event->position();
    dragTo(event->position());
}

void LargeView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !ready()) {
        return;
    }
    last_double_click_ = event->position();
    last_double_click_time_ = event->timestamp();
    drag_unit_ = Unit::Word;
    drag_origin_ = unitAt(textAt(event->position()), Unit::Word);
    drag_point_ = event->position();
    dragTo(event->position());
}

void LargeView::dragTo(QPointF point) {
    if (!drag_origin_) {
        return;
    }
    const Range unit = unitAt(textAt(point), drag_unit_);
    if (unit.begin < drag_origin_->begin) {
        anchor_ = drag_origin_->end;
        setCaret(unit.begin, true);
    } else {
        anchor_ = drag_origin_->begin;
        setCaret(std::max(unit.end, drag_origin_->end), true);
    }
}

void LargeView::mouseMoveEvent(QMouseEvent* event) {
    if (!drag_origin_) {
        return;
    }
    drag_point_ = event->position();
    if (!drag_scroll_.isActive()) {
        drag_scroll_.start();
    }
    dragTo(drag_point_);
}

void LargeView::mouseReleaseEvent(QMouseEvent* /*event*/) {
    if (drag_origin_ && anchor_ != caret_) {
        copy(true);
    }
    mouseUngrabEvent();
}

void LargeView::mouseUngrabEvent() {
    drag_origin_.reset();
    drag_scroll_.stop();
    setKeepMouseGrab(false);
}

void LargeView::wheelEvent(QWheelEvent* event) {
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        event->ignore(); // zoom, in the window
        return;
    }
    Q_EMIT scrolledByUser();
    if (!event->pixelDelta().isNull()) {
        wheel_glide_.stop();
        scrollBy(-event->pixelDelta().x(), -event->pixelDelta().y());
        return;
    }
    const QPointF steps = QPointF(event->angleDelta()) / 120.0;
    if (steps.x() != 0) {
        scrollBy(-steps.x() * lines_per_wheel_step * layouts_.rowHeight(), 0);
    }
    if (steps.y() != 0) {
        const bool running = wheel_glide_.state() == QAbstractAnimation::Running;
        const double left = running ? wheel_target_ - wheel_done_ : 0;
        wheel_target_ = left - (steps.y() * lines_per_wheel_step * layouts_.rowHeight());
        wheel_done_ = 0;
        wheel_glide_.stop();
        wheel_glide_.setStartValue(0.0);
        wheel_glide_.setEndValue(wheel_target_);
        wheel_glide_.start();
    }
}

void LargeView::focusInEvent(QFocusEvent* event) {
    QQuickItem::focusInEvent(event);
    update();
}

void LargeView::focusOutEvent(QFocusEvent* event) {
    QQuickItem::focusOutEvent(event);
    update();
}

// ---------------------------------------------------------------- commands

void LargeView::run(CommandId command) {
    if (command == CommandId::SelectAll) {
        anchor_ = 0;
        setCaret(file_->text()->size(), true);
    } else if (command == CommandId::Copy) {
        copy(false);
    }
}

void LargeView::copy(bool primary) {
    QClipboard* clipboard = QGuiApplication::clipboard();
    const std::uint64_t begin = std::min(anchor_, caret_);
    const std::uint64_t end = std::max(anchor_, caret_);
    if (begin == end ||
        (primary && (!clipboard->supportsSelection() || end - begin > most_offered_text))) {
        return;
    }
    std::string content;
    if (filters()) { // only the lines that show
        const LargeText& text = *file_->text();
        const auto& lines = file_->find()->lines();
        for (auto line = std::ranges::lower_bound(lines, text.line_start(begin));
             line != lines.end() && *line < end && content.size() <= large_file_size; ++line) {
            const std::uint64_t from = std::max(begin, *line);
            const std::uint64_t to = std::min(end, text.line(*line).next.value_or(text.size()));
            if (to > from) {
                content += text.read(from, static_cast<std::size_t>(std::min<std::uint64_t>(
                                               to - from, large_file_size + 1)));
            }
        }
    } else if (end - begin <= large_file_size) {
        content = file_->text()->read(begin, static_cast<std::size_t>(end - begin));
    }
    if (content.empty() || content.size() > large_file_size) {
        Q_EMIT file_->told(tr("This is too much for the clipboard. Select less than %1.")
                               .arg(LargeFile::nameOf(large_file_size)));
        return;
    }
    clipboard->setText(QString::fromStdString(content),
                       primary ? QClipboard::Selection : QClipboard::Clipboard);
}

} // namespace ord
