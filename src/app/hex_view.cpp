// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "hex_view.h"

#include "scene.h"

#include <QFontMetricsF>
#include <QKeyEvent>
#include <QQuickWindow>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <utility>

namespace ord {
namespace {

using Column = HexViewer::Column;

constexpr double rows_per_wheel_step = 3;
constexpr double left_margin = 12;
constexpr double caret_width = 2;

struct RowNode {
    QSGTransformNode* node = nullptr;
    std::string bytes;
    bool visible = false;
};

class ViewNode : public QSGNode {
public:
    ViewNode() {
        for (QSGNode* node : {&marks, &text, &front}) {
            node->setFlag(OwnedByParent, false);
            appendChildNode(node);
        }
    }
    QSGNode marks;
    QSGNode text;
    QSGNode front;
    std::unordered_map<std::uint64_t, RowNode> rows;
    // The rows are made again if one of these is another.
    QFont font;
    QColor text_color;
    QColor gutter_color;
    int in_row = 0;
    int digits = 0;
};

} // namespace

HexView::HexView(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setCursor(Qt::IBeamCursor);
    setActiveFocusOnTab(true);
    connect(this, &HexView::changed, this, &QQuickItem::update);
    wheel_glide_.setDuration(120);
    wheel_glide_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&wheel_glide_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        const double now = value.toDouble();
        scrollBy(now - std::exchange(wheel_done_, now));
    });
    drag_scroll_.setInterval(16);
    connect(&drag_scroll_, &QTimer::timeout, this, [this] {
        const double over = drag_point_.y() < 0          ? drag_point_.y()
                            : drag_point_.y() > height() ? drag_point_.y() - height()
                                                         : 0;
        if (over != 0) {
            scrollBy(over / 4);
            dragTo(drag_point_);
        }
    });
}

HexView::~HexView() {
    if (file_ != nullptr) {
        file_->top = top_ * static_cast<std::uint64_t>(in_row_);
    }
}

void HexView::setFile(HexViewer* file) {
    if (file == file_) {
        return;
    }
    if (file_ != nullptr) {
        file_->top = top_ * static_cast<std::uint64_t>(in_row_);
        file_->disconnect(this);
    }
    file_ = file;
    if (file != nullptr) {
        connect(file, &HexViewer::bytesChanged, this, [this] {
            layOut();
            Q_EMIT scrolled();
        });
        connect(file, &HexViewer::caretChanged, this, &QQuickItem::update);
        connect(file, &HexViewer::columnChanged, this, &QQuickItem::update);
        connect(file, &HexViewer::placeWanted, this, [this] { showCaret(true); });
        layOut();
        top_ = file->top / static_cast<std::uint64_t>(in_row_);
        hidden_ = 0;
        clampTop();
    }
    Q_EMIT changed();
    Q_EMIT scrolled();
}

void HexView::setFont(const QFont& font) {
    if (font != font_) {
        font_ = font;
        layOut();
        Q_EMIT changed();
    }
}

void HexView::setTopInset(double inset) {
    if (const double before = std::exchange(top_inset_, inset); before != inset) {
        if (top_ == 0 && hidden_ <= 0) {
            hidden_ = -inset;
        }
        clampTop();
        Q_EMIT changed();
        Q_EMIT scrolled();
    }
}

void HexView::componentComplete() {
    QQuickItem::componentComplete();
    layOut();
}

void HexView::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size()) {
        layOut();
        Q_EMIT scrolled();
    }
}

// ---------------------------------------------------------------- places

std::uint64_t HexView::rows() const {
    const auto in_row = static_cast<std::uint64_t>(in_row_);
    return (size() / in_row) + (size() % in_row != 0 ? 1 : 0);
}

int HexView::screenRows() const {
    return static_cast<int>(std::ceil(height() / row_height_)) + 1;
}

void HexView::layOut() {
    const double ratio = window() != nullptr ? window()->effectiveDevicePixelRatio() : 1;
    const auto snap = [ratio](double value) { return std::round(value * ratio) / ratio; };
    const QFontMetricsF metrics(font_);
    const double text_height = metrics.ascent() + metrics.descent();
    row_height_ = std::max(1.0, snap(text_height * 1.3));
    baseline_ = snap(((row_height_ - text_height) / 2) + metrics.ascent());
    character_ = std::max(1.0, metrics.horizontalAdvance(u'0'));
    digits_ = std::max(8, static_cast<int>(QString::number(qulonglong{size()}, 16).size()));
    const std::uint64_t first = top_ * static_cast<std::uint64_t>(in_row_);
    for (in_row_ = 16; in_row_ > 4 && textX(in_row_) + character_ > width(); in_row_ /= 2) {
    }
    top_ = first / static_cast<std::uint64_t>(in_row_);
    clampTop();
    update();
}

// "00000010  FF D8 FF E0 00 10 4A 46  49 46 00 01 …  ÿØ..", with a gap after each 8 bytes
double HexView::hexX(int index) const {
    const int gaps = index / 8;
    return left_margin + ((digits_ + 2 + (index * 3) + gaps) * character_);
}

double HexView::textX(int index) const {
    return hexX(in_row_ - 1) + ((4 + index) * character_);
}

QPointF HexView::pointOf(std::uint64_t offset, Column column) const {
    const auto in_row = static_cast<std::uint64_t>(in_row_);
    const int index = static_cast<int>(offset % in_row);
    const std::uint64_t line = offset / in_row;
    const double row = static_cast<double>(line) - static_cast<double>(top_);
    const double x =
        column == Column::Hex ? hexX(index) + character_ : textX(index) + (character_ / 2);
    return {x, ((row + 0.5) * row_height_) - hidden_};
}

HexView::Place HexView::placeAt(QPointF point, std::optional<Column> column) const {
    const Column in =
        column.value_or(point.x() < textX(0) - (character_ * 1.5) ? Column::Hex : Column::Text);
    int index = 0;
    while (index + 1 < in_row_ &&
           point.x() >=
               (in == Column::Hex ? hexX(index + 1) - (character_ / 2) : textX(index + 1))) {
        ++index;
    }
    const double row =
        std::max(0.0, static_cast<double>(top_) + std::floor((point.y() + hidden_) / row_height_));
    const std::uint64_t last = size() - std::min<std::uint64_t>(size(), 1);
    const std::uint64_t in_row = std::min(static_cast<std::uint64_t>(row), rows());
    return {.offset = std::min(last, (in_row * static_cast<std::uint64_t>(in_row_)) +
                                         static_cast<std::uint64_t>(index)),
            .column = in};
}

// ---------------------------------------------------------------- scroll

void HexView::clampTop() {
    const std::uint64_t all = rows();
    const double shown = (height() - bottom_inset_) / row_height_;
    const double most = std::max(static_cast<double>(all) - shown, -top_inset_ / row_height_);
    if (static_cast<double>(top_) + (hidden_ / row_height_) > most) {
        top_ = static_cast<std::uint64_t>(std::max(0.0, std::floor(most)));
        hidden_ = (most - static_cast<double>(top_)) * row_height_;
    }
    if (top_ == 0) {
        hidden_ = std::max(hidden_, -top_inset_);
    }
}

void HexView::scrollBy(double dy) {
    const std::pair before(top_, hidden_);
    hidden_ += dy;
    const double steps = std::floor(hidden_ / row_height_);
    if (steps < 0) {
        const std::uint64_t up = std::min(top_, static_cast<std::uint64_t>(-steps));
        top_ -= up;
        hidden_ += static_cast<double>(up) * row_height_;
    } else {
        top_ += static_cast<std::uint64_t>(steps);
        hidden_ -= steps * row_height_;
    }
    clampTop();
    if (before != std::pair(top_, hidden_)) {
        update();
        Q_EMIT scrolled();
    }
}

double HexView::scrollPosition() const {
    const auto all = static_cast<double>(std::max<std::uint64_t>(rows(), 1));
    return std::max(0.0, (static_cast<double>(top_) + (hidden_ / row_height_)) / all);
}

double HexView::visiblePart() const {
    return (height() - bottom_inset_) / row_height_ /
           static_cast<double>(std::max<std::uint64_t>(rows(), 1));
}

void HexView::scrollToPart(double position) {
    Q_EMIT scrolledByUser();
    wheel_glide_.stop();
    const double row = std::clamp(position, 0.0, 1.0) * static_cast<double>(rows());
    top_ = static_cast<std::uint64_t>(row);
    hidden_ = position <= 0 ? -top_inset_ : (row - std::floor(row)) * row_height_;
    clampTop();
    update();
    Q_EMIT scrolled();
}

void HexView::showCaret(bool middle) {
    if (file_ == nullptr) {
        return;
    }
    const double top = pointOf(file_->caret(), Column::Hex).y() - (row_height_ / 2);
    const double lowest = std::max(top_inset_, height() - bottom_inset_ - row_height_);
    if (top < top_inset_ || top > lowest) {
        const std::uint64_t row = file_->caret() / static_cast<std::uint64_t>(in_row_);
        const double wanted = middle ? std::floor(height() / row_height_ / 2) * row_height_
                              : top < top_inset_ ? top_inset_
                                                 : lowest;
        top_ = row;
        hidden_ = 0;
        scrollBy(-wanted);
    }
    update();
    Q_EMIT scrolled();
}

// ---------------------------------------------------------------- looks

QSGNode* HexView::updatePaintNode(QSGNode* old, UpdatePaintNodeData* /*data*/) {
    auto* root = static_cast<ViewNode*>(old);
    if (root == nullptr) {
        root = new ViewNode;
    }
    scene::remove_children(&root->marks);
    scene::remove_children(&root->front);
    if (root->font != font_ || root->text_color != text_color_ ||
        root->gutter_color != gutter_color_ || root->in_row != in_row_ || root->digits != digits_) {
        scene::remove_children(&root->text);
        root->rows.clear();
        root->font = font_;
        root->text_color = text_color_;
        root->gutter_color = gutter_color_;
        root->in_row = in_row_;
        root->digits = digits_;
    }
    for (auto& [row, node] : root->rows) {
        node.visible = false;
    }
    if (file_ == nullptr) {
        return root;
    }
    const double ratio = window()->effectiveDevicePixelRatio();
    const auto snap = [ratio](double value) { return std::round(value * ratio) / ratio; };
    const double scroll = snap(hidden_);
    const auto in_row = static_cast<std::uint64_t>(in_row_);
    const auto [first, last] = file_->selected();
    const HexFile& file = file_->bytes();
    const std::string all =
        file.read(top_ * in_row, static_cast<std::size_t>(screenRows()) * in_row);
    for (std::size_t at = 0; at < all.size(); at += in_row) {
        const std::string bytes = all.substr(at, in_row);
        const std::uint64_t begin = (top_ * in_row) + at;
        const std::size_t row = at / in_row;
        const double y = (static_cast<double>(row) * row_height_) - scroll;

        RowNode& node = root->rows[begin];
        node.visible = true;
        if (node.node != nullptr && node.bytes != bytes) {
            delete node.node;
            node.node = nullptr;
        }
        if (node.node == nullptr) {
            node.bytes = bytes;
            node.node = new QSGTransformNode;
            const auto add = [&](const QString& text, double x, const QColor& color) {
                QTextLayout layout(text, font_);
                layout.beginLayout();
                QTextLine line = layout.createLine();
                line.setLineWidth(width() * 2);
                line.setPosition(QPointF(0, baseline_ - line.ascent()));
                layout.endLayout();
                QSGTransformNode* part = scene::text_node(window(), &layout, color);
                scene::place(part, x, 0);
                node.node->appendChildNode(part);
            };
            add(QString::number(qulonglong{begin}, 16).toUpper().rightJustified(digits_, u'0'),
                left_margin, gutter_color_);
            for (std::size_t half = 0; half < bytes.size(); half += 8) {
                add(QString::fromStdString(hex_text(bytes.substr(half, 8))),
                    hexX(static_cast<int>(half)), text_color_);
            }
            add(QString::fromStdString(printable_text(bytes)), textX(0), text_color_);
            root->text.appendChildNode(node.node);
        }
        scene::place(node.node, 0, y);

        for (int i = 0; std::cmp_less(i, bytes.size()); ++i) {
            const std::uint64_t offset = begin + static_cast<std::uint64_t>(i);
            const bool selected = file_->hasSelection() && offset >= first && offset <= last;
            const auto mark = [&](const QColor& color, bool joined) {
                // Up to the next byte, so that a selection is one area
                const bool more = joined && offset < last && i + 1 < in_row_;
                const double right = more ? hexX(i + 1) : hexX(i) + (2 * character_);
                scene::add_rectangle(window(), &root->marks,
                                     {hexX(i), y, right - hexX(i), row_height_}, color);
                scene::add_rectangle(window(), &root->marks, {textX(i), y, character_, row_height_},
                                     color);
            };
            if (selected) {
                mark(selection_color_, true);
            }
            if (file.is_changed(offset)) {
                mark(changed_color_, false);
            }
            if (offset != file_->caret()) {
                continue;
            }
            // A line in the column of the keyboard, and a frame below the byte in the other one
            const bool hex = file_->column() == Column::Hex;
            const double x = hex ? hexX(i) + (file_->lowDigit() ? character_ : 0) : textX(i);
            const double other = hex ? textX(i) : hexX(i);
            scene::add_rectangle(window(), &root->front,
                                 {other, y + row_height_ - 2, (hex ? 1 : 2) * character_, 2},
                                 caret_color_);
            if (hasActiveFocus()) {
                scene::add_rectangle(window(), &root->front, {x - 1, y, caret_width, row_height_},
                                     caret_color_);
            }
        }
    }
    std::erase_if(root->rows, [](auto& each) {
        if (!each.second.visible) {
            delete each.second.node;
            return true;
        }
        return false;
    });
    return root;
}

// ---------------------------------------------------------------- keys

void HexView::keyPressEvent(QKeyEvent* event) {
    if (file_ == nullptr || size() == 0) {
        event->ignore();
        return;
    }
    const bool select = event->modifiers().testFlag(Qt::ShiftModifier);
    const bool control = event->modifiers().testFlag(Qt::ControlModifier);
    const auto in_row = static_cast<std::uint64_t>(in_row_);
    const std::uint64_t caret = file_->caret();
    const std::uint64_t last = size() - 1;
    const std::uint64_t page = in_row * static_cast<std::uint64_t>(std::max(1, screenRows() - 4));
    const auto go = [&](std::uint64_t offset) {
        Q_EMIT scrolledByUser();
        wheel_glide_.stop();
        file_->setCaret(offset, select);
        showCaret(false);
    };
    const auto up = [&](std::uint64_t by) { go(caret >= by ? caret - by : caret % in_row); };
    const auto down = [&](std::uint64_t by) {
        const std::uint64_t left = (last - caret) / in_row * in_row;
        go(caret + by <= last ? caret + by : left > 0 ? caret + left : last);
    };
    switch (event->key()) {
    case Qt::Key_Up:
        up(in_row);
        return;
    case Qt::Key_Down:
        down(in_row);
        return;
    case Qt::Key_PageUp:
        up(page);
        return;
    case Qt::Key_PageDown:
        down(page);
        return;
    case Qt::Key_Left:
        go(!select && file_->hasSelection() ? file_->selected().first
                                            : caret - std::min<std::uint64_t>(caret, 1));
        return;
    case Qt::Key_Right:
        go(!select && file_->hasSelection() ? file_->selected().second : std::min(caret + 1, last));
        return;
    case Qt::Key_Home:
        go(control ? 0 : caret - (caret % in_row));
        return;
    case Qt::Key_End:
        go(control ? last : std::min(last, caret - (caret % in_row) + in_row - 1));
        return;
    case Qt::Key_Tab:
    case Qt::Key_Backtab:
        if (control) {
            break;
        }
        file_->setColumn(file_->column() == Column::Hex ? Column::Text : Column::Hex);
        return;
    default:
        break;
    }
    bool typed = false;
    if (!control && !event->modifiers().testAnyFlags(Qt::AltModifier | Qt::MetaModifier)) {
        for (const QChar letter : event->text()) {
            typed = file_->type(letter) || typed;
        }
    }
    if (typed) {
        showCaret(false);
    } else {
        event->ignore();
    }
}

// ---------------------------------------------------------------- mouse

void HexView::mousePressEvent(QMouseEvent* event) {
    forceActiveFocus(Qt::MouseFocusReason);
    if (file_ == nullptr) {
        return;
    }
    const Place place = placeAt(event->position(), {});
    file_->setColumn(place.column);
    if (event->button() == Qt::RightButton) {
        const auto [first, last] = file_->selected();
        if (place.offset < first || place.offset > last) {
            file_->setCaret(place.offset);
        }
        Q_EMIT menuWanted(event->position());
        return;
    }
    file_->setCaret(place.offset, event->modifiers().testFlag(Qt::ShiftModifier));
    drag_column_ = place.column;
    drag_point_ = event->position();
    setKeepMouseGrab(true);
}

void HexView::dragTo(QPointF point) {
    if (file_ != nullptr && drag_column_) {
        file_->setCaret(placeAt(point, drag_column_).offset, true);
    }
}

void HexView::mouseMoveEvent(QMouseEvent* event) {
    if (!drag_column_) {
        return;
    }
    drag_point_ = event->position();
    if (!drag_scroll_.isActive()) {
        drag_scroll_.start();
    }
    dragTo(drag_point_);
}

void HexView::mouseReleaseEvent(QMouseEvent* /*event*/) {
    mouseUngrabEvent();
}

void HexView::mouseUngrabEvent() {
    drag_column_.reset();
    drag_scroll_.stop();
    setKeepMouseGrab(false);
}

void HexView::wheelEvent(QWheelEvent* event) {
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        event->ignore(); // zoom, in the window
        return;
    }
    Q_EMIT scrolledByUser();
    if (!event->pixelDelta().isNull()) {
        wheel_glide_.stop();
        scrollBy(-event->pixelDelta().y());
        return;
    }
    const double steps = event->angleDelta().y() / 120.0;
    if (steps != 0) {
        const bool running = wheel_glide_.state() == QAbstractAnimation::Running;
        const double left = running ? wheel_target_ - wheel_done_ : 0;
        wheel_target_ = left - (steps * rows_per_wheel_step * row_height_);
        wheel_done_ = 0;
        wheel_glide_.stop();
        wheel_glide_.setStartValue(0.0);
        wheel_glide_.setEndValue(wheel_target_);
        wheel_glide_.start();
    }
}

void HexView::focusInEvent(QFocusEvent* event) {
    QQuickItem::focusInEvent(event);
    update();
}

void HexView::focusOutEvent(QFocusEvent* event) {
    QQuickItem::focusOutEvent(event);
    update();
}

} // namespace ord
