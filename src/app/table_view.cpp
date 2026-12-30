// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "table_view.h"

#include "scene.h"

#include <QAccessible>
#include <QKeyEvent>
#include <QLocale>
#include <QQuickWindow>
#include <QSGClipNode>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <utility>

namespace ord {
namespace {

constexpr double usual_row = 28;
constexpr double margin = 10; // on each side of a text
constexpr double narrowest = 44;
constexpr double widest = 360;
constexpr double header_padding = 12;
constexpr double header_button = 26; // for the filter button and the arrow
constexpr double lines_per_wheel_step = 3;
constexpr std::size_t cells_to_measure = 20'000;
constexpr std::size_t rows_to_measure = 500;
constexpr qsizetype longest_shown = 400;

// The first line of a cell, with a mark if there is more
QString shown_text(const std::string& cell) {
    const std::size_t end = std::min(cell.find_first_of("\r\n"), cell.size());
    const QString line = QString::fromUtf8(cell.data(), static_cast<qsizetype>(end));
    return end < cell.size() ? line + u'…' : line;
}

struct CellNode {
    QSGTransformNode* node = nullptr;
    bool visible = false;
};

class ViewNode : public QSGNode {
public:
    ViewNode() {
        clip.setIsRectangular(true);
        clip.setGeometry(&clip_geometry);
        for (QSGNode* node : {&back, static_cast<QSGNode*>(&clip), &numbers}) {
            node->setFlag(OwnedByParent, false);
            appendChildNode(node);
        }
        for (QSGNode* node : {&lines, &cells}) {
            node->setFlag(OwnedByParent, false);
            clip.appendChildNode(node);
        }
    }
    QSGNode back;
    QSGGeometry clip_geometry{QSGGeometry::defaultAttributes_Point2D(), 4};
    QSGClipNode clip;
    QSGNode lines;
    QSGNode cells;
    QSGNode numbers;
    std::unordered_map<std::uint64_t, CellNode> nodes;
    // The nodes are made again if one of these is another.
    std::shared_ptr<const CsvTable> table;
    std::vector<double> widths;
    QFont font;
    QColor text_color;
    QColor gutter_color;
    QColor line_color;
};

} // namespace

TableView::TableView(QQuickItem* parent) : QQuickItem(parent), metrics_(font_) {
    setFlag(ItemHasContents);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setActiveFocusOnTab(true);
    connect(this, &TableView::lookChanged, this, &TableView::hasMoved);
    wheel_glide_.setDuration(120);
    wheel_glide_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&wheel_glide_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        const double now = value.toDouble();
        scrollBy(0, now - std::exchange(wheel_done_, now));
    });
    drag_scroll_.setInterval(16);
    connect(&drag_scroll_, &QTimer::timeout, this, [this] {
        const double top = drag_point_.y() - headerHeight();
        const double over = top < 0 ? top : std::max(0.0, drag_point_.y() - height());
        if (over != 0) {
            scrollBy(0, over / 4);
            dragTo(drag_point_);
        }
    });
}

TableView::~TableView() = default;

void TableView::setTable(TablePreview* table) {
    if (table == table_) {
        return;
    }
    if (table_ != nullptr) {
        table_->disconnect(this);
    }
    table_ = table;
    if (table != nullptr) {
        connect(table, &TablePreview::columnsChanged, this, &TableView::measureColumns);
        connect(table, &TablePreview::changed, this, [this] {
            anchor_ = std::min(anchor_, count());
            caret_ = std::min(caret_, count());
            measure();
            hasMoved();
        });
        connect(table, &TablePreview::selectionChanged, this, &QQuickItem::update);
        connect(table, &Preview::lineWanted, this, &TableView::showLine);
        measureColumns();
    }
    Q_EMIT lookChanged();
}

void TableView::setFont(const QFont& font) {
    if (font != font_) {
        font_ = font;
        measureColumns();
        Q_EMIT lookChanged();
    }
}

void TableView::setZoom(double zoom) {
    if (zoom != zoom_) {
        if (table_ != nullptr) {
            table_->scroll_x *= zoom / zoom_;
        }
        zoom_ = zoom;
        measureColumns();
        Q_EMIT lookChanged();
    }
}

void TableView::componentComplete() {
    QQuickItem::componentComplete();
    measureColumns();
    if (table_ != nullptr && table_->isReady()) {
        showLine(table_->topLine());
    }
}

void TableView::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size()) {
        hasMoved();
    }
}

// ---------------------------------------------------------------- places

double TableView::headerHeight() const {
    return std::ceil(QFontMetricsF(header_font_).height() + header_padding);
}

void TableView::measure() {
    metrics_ = QFontMetricsF(font_);
    row_height_ = std::round(usual_row * zoom_);
    const double text_height = metrics_.ascent() + metrics_.descent();
    baseline_ = std::round(((row_height_ - text_height) / 2) + metrics_.ascent());
    const std::size_t rows = table_ != nullptr && table_->isReady() ? table_->table()->rows() : 0;
    const std::size_t last = rows > 0 ? table_->table()->line(rows - 1) + 1 : 1;
    gutter_width_ = std::ceil(
        (static_cast<double>(std::max<qsizetype>(2, QString::number(qulonglong{last}).size())) *
         metrics_.horizontalAdvance(u'0')) +
        (2 * margin));
}

void TableView::measureColumns() {
    measure();
    widths_.clear();
    if (table_ != nullptr && table_->isReady() && isComponentComplete()) {
        for (std::size_t column = 0; column < table_->table()->columns(); ++column) {
            const auto chosen = table_->widths.find(column);
            widths_.push_back(chosen != table_->widths.end()
                                  ? std::round(chosen->second * zoom_)
                                  : naturalWidth(static_cast<int>(column), false));
        }
    }
    lefts_.assign(1, 0);
    for (const double width : widths_) {
        lefts_.push_back(lefts_.back() + width);
    }
    hasMoved();
}

double TableView::naturalWidth(int column, bool all) const {
    const CsvTable& table = *table_->table();
    const auto index = static_cast<std::size_t>(column);
    const QFontMetricsF header(header_font_);
    double width = header.horizontalAdvance(table_->nameOf(column)) + (header_button * 1.6);
    const std::size_t rows =
        all ? table.rows()
            : std::min({table.rows(), rows_to_measure,
                        std::max<std::size_t>(20, cells_to_measure / table.columns())});
    std::size_t longest = 0;
    for (std::size_t row = 0; row < rows; ++row) {
        const std::string cell = table.cell(row, index);
        // Shorter ones are narrower, in a font for code.
        if (cell.size() * 10 >= longest * 9) {
            longest = std::max(longest, cell.size());
            width =
                std::max(width, metrics_.horizontalAdvance(shown_text(cell).left(longest_shown)));
        }
    }
    return std::ceil(
        std::clamp(width + (2 * margin) + 1, narrowest * zoom_, (all ? 4 : 1) * widest * zoom_));
}

double TableView::leftOf(int column) const {
    const auto index = static_cast<std::size_t>(std::max(0, column));
    return index < lefts_.size() ? gutter_width_ + lefts_[index] -
                                       std::round(table_ != nullptr ? table_->scroll_x : 0)
                                 : 0;
}

double TableView::widthOf(int column) const {
    return column >= 0 && std::cmp_less(column, widths_.size())
               ? widths_[static_cast<std::size_t>(column)]
               : 0;
}

void TableView::setWidthOf(int column, double width) {
    if (column < 0 || std::cmp_greater_equal(column, widths_.size())) {
        return;
    }
    const auto index = static_cast<std::size_t>(column);
    width = std::round(std::max(width, narrowest * zoom_));
    table_->widths[index] = width / zoom_;
    const double more = width - widths_[index];
    widths_[index] = width;
    for (std::size_t i = index + 1; i < lefts_.size(); ++i) {
        lefts_[i] += more;
    }
    hasMoved();
}

void TableView::fitColumn(int column) {
    if (column >= 0 && std::cmp_less(column, widths_.size())) {
        setWidthOf(column, naturalWidth(column, true));
    }
}

void TableView::showColumn(int column) {
    const double left = leftOf(column) - gutter_width_;
    const double room = width() - gutter_width_;
    if (left < 0) {
        scrollBy(left, 0);
    } else if (left + widthOf(column) > room) {
        scrollBy(std::min(left, left + widthOf(column) - room), 0);
    }
}

std::optional<int> TableView::columnAt(double x) const {
    if (table_ == nullptr || x < gutter_width_ || lefts_.size() < 2) {
        return {};
    }
    const double inside = x - gutter_width_ + table_->scroll_x;
    const auto after = std::ranges::upper_bound(lefts_, inside);
    if (after == lefts_.end()) {
        return {};
    }
    return static_cast<int>(after - lefts_.begin()) - 1;
}

std::optional<std::size_t> TableView::placeAt(QPointF point) const {
    if (count() == 0) {
        return {};
    }
    const double row = table_->scroll_row + ((point.y() - headerHeight()) / row_height_);
    if (row >= static_cast<double>(count())) {
        return {};
    }
    return static_cast<std::size_t>(std::max(0.0, row));
}

// ---------------------------------------------------------------- scroll

void TableView::clamp() {
    if (table_ == nullptr || !table_->isReady() || width() <= 0) {
        return;
    }
    const double rows = std::max(1.0, contentHeight() / row_height_);
    table_->scroll_row =
        std::clamp(table_->scroll_row, 0.0, std::max(0.0, static_cast<double>(count()) - rows));
    const double most = lefts_.back() + (2 * margin) - (width() - gutter_width_);
    table_->scroll_x = std::clamp(table_->scroll_x, 0.0, std::max(0.0, most));
}

void TableView::hasMoved() {
    if (lefts_.empty()) {
        lefts_.push_back(0);
    }
    clamp();
    const double left = table_ != nullptr ? table_->scroll_x : 0;
    const auto first = std::ranges::upper_bound(lefts_, left);
    const auto last = std::ranges::lower_bound(lefts_, left + width() - gutter_width_);
    first_column_ = std::max(0, static_cast<int>(first - lefts_.begin()) - 1);
    shown_columns_ = std::clamp(static_cast<int>(last - lefts_.begin()) - first_column_, 0,
                                static_cast<int>(widths_.size()) - first_column_);
    if (table_ != nullptr && count() > 0) {
        const auto place = std::min(static_cast<std::size_t>(table_->scroll_row), count() - 1);
        table_->setTopLine(
            place == 0 ? 0 : static_cast<double>(table_->table()->line(table_->rows()[place])));
    }
    ++places_;
    hover({});
    update();
    Q_EMIT moved();
    Q_EMIT scrolled();
}

void TableView::showLine(double line) {
    if (count() == 0) {
        return;
    }
    const auto row = static_cast<std::uint32_t>(
        table_->table()->row_at_line(static_cast<std::size_t>(std::max(0.0, line))));
    const auto& rows = table_->rows();
    const auto place =
        table_->order() ? std::ranges::find(rows, row) : std::ranges::lower_bound(rows, row);
    table_->scroll_row = line <= 0 ? 0 : static_cast<double>(place - rows.begin());
    hasMoved();
}

void TableView::scrollBy(double dx, double dy) {
    if (table_ != nullptr) {
        table_->scroll_x += dx;
        table_->scroll_row += dy / row_height_;
        hasMoved();
    }
}

double TableView::scrollPosition() const {
    return table_ == nullptr || count() == 0 ? 0
                                             : table_->scroll_row / static_cast<double>(count());
}

double TableView::visiblePart() const {
    return contentHeight() / row_height_ / static_cast<double>(std::max<std::size_t>(count(), 1));
}

void TableView::scrollToPart(double position) {
    if (table_ != nullptr) {
        Q_EMIT scrolledByUser();
        wheel_glide_.stop();
        table_->scroll_row = position * static_cast<double>(count());
        hasMoved();
    }
}

void TableView::showPlace(std::size_t place) {
    const auto row = static_cast<double>(place);
    const double rows = contentHeight() / row_height_;
    if (row < table_->scroll_row) {
        table_->scroll_row = row;
    } else if (row + 1 > table_->scroll_row + rows) {
        table_->scroll_row = row + 1 - rows;
    }
    hasMoved();
}

// ---------------------------------------------------------------- looks

QSGNode* TableView::updatePaintNode(QSGNode* old, UpdatePaintNodeData* /*data*/) {
    auto* root = static_cast<ViewNode*>(old);
    if (root == nullptr) {
        root = new ViewNode;
    }
    scene::remove_children(&root->back);
    scene::remove_children(&root->lines);
    const auto forget_all = [root] {
        scene::remove_children(&root->cells);
        scene::remove_children(&root->numbers);
        root->nodes.clear();
    };
    if (table_ == nullptr || !table_->isReady() || width() <= 0 || height() <= 0) {
        forget_all();
        return root;
    }
    const std::shared_ptr<const CsvTable>& table = table_->table();
    if (root->table != table || root->widths != widths_ || root->font != font_ ||
        root->text_color != text_color_ || root->gutter_color != gutter_color_) {
        forget_all();
        root->table = table;
        root->widths = widths_;
        root->font = font_;
        root->text_color = text_color_;
        root->gutter_color = gutter_color_;
    }
    for (auto& [key, node] : root->nodes) {
        node.visible = false;
    }
    const double ratio = window()->effectiveDevicePixelRatio();
    const auto snap = [ratio](double value) { return std::round(value * ratio) / ratio; };
    const double header = headerHeight();
    const QRectF area(gutter_width_, header, std::max(0.0, width() - gutter_width_),
                      std::max(0.0, height() - header));
    if (root->clip.clipRect() != area) {
        root->clip.setClipRect(area);
        QSGGeometry::updateRectGeometry(&root->clip_geometry, area);
        root->clip.markDirty(QSGNode::DirtyGeometry);
    }
    const double hairline = 1 / ratio;
    const double right = std::min(width(), gutter_width_ + lefts_.back() - table_->scroll_x);
    const auto first = static_cast<std::size_t>(table_->scroll_row);
    const double hidden = (table_->scroll_row - static_cast<double>(first)) * row_height_;
    const auto text_of = [&](const QString& text, const QColor& color) {
        QTextLayout layout(text, font_);
        QTextOption option;
        option.setWrapMode(QTextOption::NoWrap);
        layout.setTextOption(option);
        layout.beginLayout();
        QTextLine line = layout.createLine();
        line.setLineWidth(1e6);
        line.setPosition(QPointF(0, baseline_ - line.ascent()));
        layout.endLayout();
        return scene::text_node(window(), &layout, color);
    };
    double bottom = header;
    for (std::size_t place = first; place < count(); ++place) {
        const double y = snap(header - hidden + (static_cast<double>(place - first) * row_height_));
        if (y >= height()) {
            break;
        }
        bottom = y + row_height_;
        const std::uint32_t row = table_->rows()[place];
        const bool selected = table_->isSelected(row);
        if (selected) {
            scene::add_rectangle(window(), &root->back, {0, y, right, row_height_},
                                 hasActiveFocus() ? selection_color_ : weak_selection_color_);
        }
        scene::add_rectangle(
            window(), &root->lines,
            {gutter_width_, y + row_height_ - hairline, right - gutter_width_, hairline},
            line_color_);
        // The number has another color if the row is selected.
        CellNode& number =
            root->nodes[(std::uint64_t{row} << 16U) | (selected ? 0xFFFFU : 0xFFFEU)];
        const QString line = QString::number(qulonglong{table->line(row)} + 1);
        if (number.node == nullptr) {
            number.node = text_of(line, selected ? text_color_ : gutter_color_);
            root->numbers.appendChildNode(number.node);
        }
        number.visible = true;
        scene::place(number.node, snap(gutter_width_ - margin - metrics_.horizontalAdvance(line)),
                     y);
        for (int column = first_column_; column < first_column_ + shown_columns_; ++column) {
            const auto index = static_cast<std::size_t>(column);
            CellNode& cell = root->nodes[(std::uint64_t{row} << 16U) | index];
            cell.visible = true;
            const double room = widths_[index] - (2 * margin);
            if (cell.node == nullptr) {
                const QString all = shown_text(table->cell(row, index));
                const QString text =
                    metrics_.elidedText(all.left(longest_shown), Qt::ElideRight, room);
                cell.node = new QSGTransformNode;
                if (!text.isEmpty()) {
                    QSGTransformNode* inside = text_of(text, text_color_);
                    scene::place(inside,
                                 table->is_number(index)
                                     ? snap(std::max(0.0, room - metrics_.horizontalAdvance(text)))
                                     : 0,
                                 0);
                    cell.node->appendChildNode(inside);
                }
                root->cells.appendChildNode(cell.node);
            }
            scene::place(cell.node, snap(leftOf(column) + margin), y);
        }
    }
    for (int column = first_column_; column < first_column_ + shown_columns_; ++column) {
        scene::add_rectangle(
            window(), &root->lines,
            {snap(leftOf(column) + widthOf(column)) - hairline, header, hairline, bottom - header},
            line_color_);
    }
    std::erase_if(root->nodes, [](auto& each) {
        if (!each.second.visible) {
            delete each.second.node;
            return true;
        }
        return false;
    });
    return root;
}

// ---------------------------------------------------------------- selection

void TableView::selectTo(std::size_t place, bool keep) {
    if (!keep) {
        table_->selectNone();
    }
    for (std::size_t i = std::min(anchor_, place); i <= std::max(anchor_, place); ++i) {
        table_->select(table_->rows()[i], true);
    }
    caret_ = place;
    Q_EMIT table_->selectionChanged();
}

void TableView::keyPressEvent(QKeyEvent* event) {
    if (count() == 0) {
        event->ignore();
        return;
    }
    const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
    const auto go = [&](std::ptrdiff_t by) {
        Q_EMIT scrolledByUser();
        wheel_glide_.stop();
        const bool any = table_->selectedCount() > 0;
        const auto now = static_cast<std::ptrdiff_t>(
            any ? caret_ : static_cast<std::size_t>(std::ceil(table_->scroll_row)));
        const auto place = static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(
            now + (any || std::abs(by) > 1 ? by : 0), 0, static_cast<std::ptrdiff_t>(count()) - 1));
        if (!shift || !any) {
            anchor_ = place;
        }
        selectTo(place, false);
        showPlace(place);
        if (QAccessible::isActive()) {
            spoken_row_ = table_->spokenRow(table_->rows()[place]);
            Q_EMIT rowSpoken();
        }
    };
    const auto page = static_cast<std::ptrdiff_t>(std::max(1.0, contentHeight() / row_height_ - 1));
    const auto all = static_cast<std::ptrdiff_t>(count());
    switch (event->key()) {
    case Qt::Key_Down:
        event->modifiers().testFlag(Qt::AltModifier) ? Q_EMIT headerWanted() : go(1);
        break;
    case Qt::Key_Up:
        go(-1);
        break;
    case Qt::Key_PageDown:
        go(page);
        break;
    case Qt::Key_PageUp:
        go(-page);
        break;
    case Qt::Key_Home:
        go(-all);
        break;
    case Qt::Key_End:
        go(all);
        break;
    case Qt::Key_Left:
        scrollBy(-60 * zoom_, 0);
        break;
    case Qt::Key_Right:
        scrollBy(60 * zoom_, 0);
        break;
    default:
        event->ignore();
    }
}

void TableView::mousePressEvent(QMouseEvent* event) {
    forceActiveFocus(Qt::MouseFocusReason);
    hover({});
    const auto place =
        event->position().y() < headerHeight() ? std::nullopt : placeAt(event->position());
    if (!place) {
        if (table_ != nullptr) {
            table_->selectNone();
            Q_EMIT table_->selectionChanged();
        }
        return;
    }
    const std::uint32_t row = table_->rows()[*place];
    const bool control = event->modifiers().testFlag(Qt::ControlModifier);
    if (event->button() == Qt::RightButton) {
        if (!table_->isSelected(row)) {
            anchor_ = *place;
            selectTo(*place, false);
        }
        table_->setMenuCell(row, columnAt(event->position().x()));
        Q_EMIT menuWanted(event->position());
        return;
    }
    if (event->modifiers().testFlag(Qt::ShiftModifier) && table_->selectedCount() > 0) {
        selectTo(*place, control);
    } else if (control && table_->isSelected(row)) {
        table_->select(row, false);
        anchor_ = caret_ = *place;
        Q_EMIT table_->selectionChanged();
        return;
    } else {
        anchor_ = *place;
        selectTo(*place, control);
    }
    dragging_ = true;
    drag_keeps_ = control;
    drag_point_ = event->position();
    setKeepMouseGrab(true);
}

void TableView::dragTo(QPointF point) {
    if (count() > 0) {
        point.setY(std::max(point.y(), headerHeight()));
        selectTo(placeAt(point).value_or(count() - 1), drag_keeps_);
    }
}

void TableView::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_) {
        drag_point_ = event->position();
        if (!drag_scroll_.isActive()) {
            drag_scroll_.start();
        }
        dragTo(drag_point_);
    }
}

void TableView::mouseReleaseEvent(QMouseEvent* /*event*/) {
    mouseUngrabEvent();
}

void TableView::mouseUngrabEvent() {
    dragging_ = false;
    drag_scroll_.stop();
    setKeepMouseGrab(false);
}

void TableView::hover(std::optional<QPointF> point) {
    QString text;
    QRectF area;
    if (point && point->y() > headerHeight()) {
        const auto place = placeAt(*point);
        const auto column = columnAt(point->x());
        if (place && column) {
            const std::string cell =
                table_->table()->cell(table_->rows()[*place], static_cast<std::size_t>(*column));
            const QString all = shown_text(cell);
            if (all.size() > longest_shown || cell.find('\n') != std::string::npos ||
                metrics_.horizontalAdvance(all) > widthOf(*column) - (2 * margin) + 0.5) {
                text = QString::fromUtf8(cell.data(), static_cast<qsizetype>(
                                                          std::min<std::size_t>(cell.size(), 4000)))
                           .left(1000);
                area = QRectF(leftOf(*column),
                              headerHeight() + ((static_cast<double>(*place) - table_->scroll_row) *
                                                row_height_),
                              widthOf(*column), row_height_);
            }
        }
    }
    if (text != hidden_text_ || area != hidden_area_) {
        hidden_text_ = std::move(text);
        hidden_area_ = area;
        Q_EMIT hoverChanged();
    }
}

void TableView::hoverMoveEvent(QHoverEvent* event) {
    hover(event->position());
}

void TableView::hoverLeaveEvent(QHoverEvent* /*event*/) {
    hover({});
}

void TableView::wheelEvent(QWheelEvent* event) {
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
        scrollBy(-steps.x() * lines_per_wheel_step * row_height_, 0);
    }
    if (steps.y() != 0) {
        const bool running = wheel_glide_.state() == QAbstractAnimation::Running;
        const double left = running ? wheel_target_ - wheel_done_ : 0;
        wheel_target_ = left - (steps.y() * lines_per_wheel_step * row_height_);
        wheel_done_ = 0;
        wheel_glide_.stop();
        wheel_glide_.setStartValue(0.0);
        wheel_glide_.setEndValue(wheel_target_);
        wheel_glide_.start();
    }
}

void TableView::focusInEvent(QFocusEvent* event) {
    QQuickItem::focusInEvent(event);
    update();
}

void TableView::focusOutEvent(QFocusEvent* event) {
    QQuickItem::focusOutEvent(event);
    update();
}

} // namespace ord
