// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
//
// The annotations in the view: with the pointer, with the keyboard, and what shows around them.
#include "pdf_view.h"

#include "scene.h"

#include <QKeyEvent>
#include <QQuickWindow>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace ord {

using Kind = PdfAnnotation::Kind;

namespace {

constexpr double sign_side = 10;  // in points
constexpr double outline = 2;     // in pixels, at all zoom levels
constexpr double around = 4;      // between an annotation and its outline
constexpr double handle = 9;      // across
constexpr double near_line = 4;   // a click this near counts
constexpr float usual_box = 200;  // the width of a text box after a click, in points
constexpr float narrow_drag = 12; // less is a click
constexpr float usual_step = 1;   // of an arrow key, in points
constexpr float large_step = 10;

QRectF scaled(const Pdf::Rect& area, QPointF origin, double scale) {
    return {origin.x() + (double{area.left} * scale), origin.y() + (double{area.top} * scale),
            double{area.right - area.left} * scale, double{area.bottom - area.top} * scale};
}

double distance(PdfPoint point, PdfPoint a, PdfPoint b) {
    const float x = b.x - a.x;
    const float y = b.y - a.y;
    const float length = (x * x) + (y * y);
    const float part =
        length > 0
            ? std::clamp((((point.x - a.x) * x) + ((point.y - a.y) * y)) / length, 0.0F, 1.0F)
            : 0;
    return std::hypot(point.x - (a.x + (part * x)), point.y - (a.y + (part * y)));
}

// Draws nothing outside of the rectangle.
QSGNode* clipped(QSGNode* parent, const QRectF& area) {
    auto* node = new QSGClipNode;
    auto* geometry = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), 4);
    QSGGeometry::updateRectGeometry(geometry, area);
    node->setGeometry(geometry);
    node->setFlag(QSGNode::OwnsGeometry);
    node->setIsRectangular(true);
    node->setClipRect(area);
    parent->appendChildNode(node);
    return node;
}

void add_circle(QSGNode* parent, QPointF center, double radius, const QColor& color, double ratio) {
    const QRectF area(center - QPointF(radius, radius), QSizeF(2 * radius, 2 * radius));
    scene::add_polygon(parent, scene::rounded(area, radius), color, ratio);
}

// As the look in the file: the same curves, with round ends and corners
void add_ink(QSGNode* parent, const std::vector<PdfPoint>& points, QPointF origin, double scale,
             double width, const QColor& color, double ratio) {
    const auto there = [&](PdfPoint point) {
        return origin + (QPointF(double{point.x}, double{point.y}) * scale);
    };
    std::vector<QPointF> line;
    for (const PdfPen::Curve& each : PdfPen::curves(points)) {
        const QPointF a = there(each.from);
        const QPointF b = there(each.bend);
        const QPointF c = there(each.to);
        if (line.empty()) {
            line.push_back(a);
        }
        const double length = QLineF(a, b).length() + QLineF(b, c).length();
        const int steps =
            each.bend == each.from ? 1 : std::clamp(static_cast<int>(length / 3), 2, 24);
        for (int i = 1; i <= steps; ++i) {
            const double t = static_cast<double>(i) / steps;
            const QPointF next = (a * (1 - t) * (1 - t)) + (b * 2 * t * (1 - t)) + (c * t * t);
            if (QLineF(line.back(), next).length() > 0.05) {
                line.push_back(next);
            }
        }
    }
    if (line.empty()) {
        return;
    }
    const double wide = width * scale;
    add_circle(parent, line.front(), wide / 2, color, ratio);
    add_circle(parent, line.back(), wide / 2, color, ratio);
    // A sharp corner parts the line.
    std::size_t begin = 0;
    for (std::size_t i = 1; i < line.size(); ++i) {
        bool sharp = i + 1 == line.size();
        if (!sharp) {
            const double turn =
                std::abs(QLineF(line[i - 1], line[i]).angleTo({line[i], line[i + 1]}));
            sharp = std::min(turn, 360 - turn) > 40;
        }
        if (sharp) {
            scene::add_line(parent, std::span(line).subspan(begin, i - begin + 1), wide, color,
                            ratio);
            add_circle(parent, line[i], wide / 2, color, ratio);
            begin = i;
        }
    }
}

} // namespace

// ---------------------------------------------------------------- places

PdfPoint PdfView::inPage(int page, QPointF point) const {
    const QPointF inside = (point - areaOf(page).topLeft()) / perPoint();
    return {.x = static_cast<float>(inside.x()), .y = static_cast<float>(inside.y())};
}

QRectF PdfView::areaOf(const PdfAnnotation& annotation) const {
    return scaled(annotation.area, areaOf(annotation.page).topLeft(), perPoint());
}

// At the end of the last line
QRectF PdfView::signOf(const PdfAnnotation& mark) const {
    if (!mark.is_mark() || mark.text.empty() || mark.lines.empty()) {
        return {};
    }
    const QRectF line = scaled(mark.lines.back(), areaOf(mark.page).topLeft(), perPoint());
    const double side = sign_side * perPoint();
    return {line.right() - (side * 0.3), line.top() - (side * 0.6), side, side};
}

PdfView::Hit PdfView::annotationAt(QPointF point) const {
    if (marks() == nullptr || pdf_ == nullptr) {
        return {};
    }
    const int page = pageAt(top() + point.y());
    if (std::cmp_greater_equal(page, pdf_->pages().size())) {
        return {};
    }
    const PdfPoint inside = inPage(page, point);
    const auto slack = static_cast<float>(near_line / perPoint());
    Hit hit;
    for (const PdfAnnotation& each : marks()->all()) { // the last one is on top
        if (each.page != page) {
            continue;
        }
        if (signOf(each).adjusted(-2, -2, 2, 2).contains(point)) {
            hit = {.id = each.id, .sign = true};
            continue;
        }
        bool on = false;
        if (each.is_mark()) {
            on = std::ranges::any_of(each.lines, [&](const Pdf::Rect& line) {
                return line.contains(inside.x, inside.y);
            });
        } else if (each.kind == Kind::Drawing && !each.strokes.empty()) {
            const auto reach = double{slack + (each.size / 2)};
            on = std::ranges::any_of(each.strokes, [&](const std::vector<PdfPoint>& stroke) {
                if (stroke.size() == 1) {
                    return distance(inside, stroke[0], stroke[0]) <= reach;
                }
                for (std::size_t i = 1; i < stroke.size(); ++i) {
                    if (distance(inside, stroke[i - 1], stroke[i]) <= reach) {
                        return true;
                    }
                }
                return false;
            });
        } else {
            on = each.area.contains(inside.x, inside.y);
        }
        if (on) {
            hit = {.id = each.id, .sign = false};
        }
    }
    return hit;
}

int PdfView::handleAt(QPointF point) const {
    const PdfAnnotation* const now = marks() != nullptr ? marks()->selected() : nullptr;
    if (now == nullptr || now->kind != Kind::TextBox || !now->can_write || marks()->limit() ||
        marks()->isTyping()) {
        return 0;
    }
    const QRectF area = areaOf(*now).adjusted(-around, -around, around, around);
    const auto near = [&](double x) {
        return QLineF(point, QPointF(x, area.center().y())).length() <= handle;
    };
    return near(area.right()) ? 1 : near(area.left()) ? -1 : 0;
}

std::optional<Qt::CursorShape> PdfView::cursorAt(QPointF point) const {
    if (marks() == nullptr || pdf_ == nullptr) {
        return std::nullopt;
    }
    if (marks()->tool() > PdfMarks::Strikethrough) {
        return Qt::CrossCursor;
    }
    if (handleAt(point) != 0) {
        return Qt::SizeHorCursor;
    }
    const Hit hit = annotationAt(point);
    const PdfAnnotation* const on = marks()->find(hit.id);
    if (on == nullptr || (on->is_mark() && !hit.sign && !marks()->isOpen())) {
        return std::nullopt;
    }
    return on->id == marks()->selectedId() && on->can_move && !marks()->limit()
               ? Qt::SizeAllCursor
               : Qt::PointingHandCursor;
}

QRectF PdfView::writingArea() const {
    if (marks() == nullptr || pdf_ == nullptr) {
        return {};
    }
    const auto id = marks()->isTyping() ? marks()->typingId() : marks()->cardId();
    if (const PdfAnnotation* const now = marks()->find(id)) {
        return now->is_mark() ? signOf(*now).united(scaled(now->lines.back(),
                                                           areaOf(now->page).topLeft(), perPoint()))
                              : areaOf(*now);
    }
    if (typed_page_ >= 0) {
        const QPointF origin = areaOf(typed_page_).topLeft();
        return {origin + (typed_area_.topLeft() * perPoint()), typed_area_.size() * perPoint()};
    }
    return {};
}

// ---------------------------------------------------------------- changes

void PdfView::takeEdits() {
    pdf_ = viewer_->pdf();
    dropShown();
    pump();
    update();
}

void PdfView::dropShown() {
    const std::vector<Key> keys = wanted();
    const auto shows = [&](int page, std::uint64_t edit) {
        return viewer_->editOf(page) >= edit && std::ranges::all_of(keys, [&](const Key& key) {
                   return key.page != page || std::ranges::any_of(tiles_, [&](const Tile& tile) {
                              return tile.key == key && isRight(tile);
                          });
               });
    };
    std::erase_if(inks_, [&](const Ink& each) { return shows(each.page, each.edit); });
    if (typed_page_ >= 0 && shows(typed_page_, typed_edit_)) {
        typed_page_ = -1;
        Q_EMIT writingMoved();
    }
}

void PdfView::markText(Kind kind) {
    const auto [from, to] = std::minmax(anchor_, caret_);
    if (pdf_ == nullptr || from == to) {
        return;
    }
    marking_.run(
        this,
        [pdf = pdf_, from, to](const std::stop_token& stop) {
            std::vector<PdfAnnotations::Mark> all;
            const int last = std::min(to.page, static_cast<int>(pdf->pages().size()) - 1);
            for (int page = from.page; page <= last && !stop.stop_requested(); ++page) {
                const auto text = pdf->text(page);
                auto lines = pdf_areas(*text, page == from.page ? from.character : 0,
                                       page == to.page ? to.character
                                                       : static_cast<int>(text->areas.size()));
                if (!lines.empty()) {
                    all.push_back({.page = page, .lines = std::move(lines)});
                }
            }
            return all;
        },
        [this, kind](const std::vector<PdfAnnotations::Mark>& all) {
            if (marks() != nullptr && !all.empty()) {
                marks()->mark(kind, all);
            }
        });
    select(caret_, caret_);
}

// ---------------------------------------------------------------- pointer

bool PdfView::pressMark(QPointF point) {
    PdfMarks* const marks = this->marks();
    if (marks == nullptr || pdf_ == nullptr) {
        return false;
    }
    if (marks->isCardOpen() || marks->isTyping()) {
        marks->isTyping() ? marks->endTyping() : marks->closeCard();
        swallow_ = true;
        return true;
    }
    const int page = pageAt(top() + point.y());
    const bool on_page = areaOf(page).contains(point);
    drag_page_ = page;
    drag_from_ = inPage(page, point);
    switch (marks->tool()) {
    case PdfMarks::Pen:
        if (on_page) {
            drag_ = Drag::Pen;
            pen_ = {};
            pen_.add(drag_from_);
            update();
        }
        return true;
    case PdfMarks::Note:
        if (on_page) {
            marks->addNote(page, drag_from_);
        }
        swallow_ = true;
        return true;
    case PdfMarks::TextBox:
        if (on_page) {
            drag_ = Drag::NewBox;
            drag_right_ = drag_from_.x;
        }
        return true;
    default:
        break;
    }
    if (const int side = handleAt(point); side != 0) {
        const PdfAnnotation& box = *marks->selected();
        drag_ = side < 0 ? Drag::LeftHandle : Drag::RightHandle;
        drag_page_ = box.page;
        drag_from_ = inPage(box.page, point);
        drag_corner_ = {.x = box.area.left, .y = box.area.top};
        drag_right_ = box.area.right;
        marks->beginDrag();
        return true;
    }
    const Hit hit = annotationAt(point);
    const PdfAnnotation* const on = marks->find(hit.id);
    if (on == nullptr) {
        marks->select(0);
        return false;
    }
    int link_page = 0;
    if (on->is_mark() && !hit.sign && !marks->isOpen() && linkAt(point, &link_page) != nullptr) {
        return false;
    }
    pressed_ = hit.id;
    pressed_sign_ = hit.sign;
    was_selected_ = marks->selectedId() == hit.id;
    if (on->is_mark() && !hit.sign) {
        return false; // a drag selects text. A click selects the mark, at its end.
    }
    marks->select(hit.id);
    if (on->can_move && !marks->limit()) {
        drag_ = Drag::Mark;
        drag_corner_ = {.x = on->area.left, .y = on->area.top};
    }
    return true;
}

bool PdfView::moveMark(QPointF point) {
    PdfMarks* const marks = this->marks();
    if (swallow_) {
        return true;
    }
    if (marks == nullptr || drag_ == Drag::None) {
        return false;
    }
    const PdfPoint now = inPage(drag_page_, point);
    switch (drag_) {
    case Drag::Pen:
        if (pen_.add(now)) {
            update();
        }
        break;
    case Drag::NewBox:
        drag_right_ = now.x;
        update();
        break;
    case Drag::Mark:
        if (moved_) {
            marks->beginDrag();
            marks->dragTo({.x = drag_corner_.x + now.x - drag_from_.x,
                           .y = drag_corner_.y + now.y - drag_from_.y});
        }
        break;
    case Drag::LeftHandle:
        marks->widen(drag_corner_.x + now.x - drag_from_.x, drag_right_);
        break;
    case Drag::RightHandle:
        marks->widen(drag_corner_.x, drag_right_ + now.x - drag_from_.x);
        break;
    default:
        return false;
    }
    return true;
}

bool PdfView::releaseMark(QPointF point) {
    PdfMarks* const marks = this->marks();
    if (swallow_) {
        return true;
    }
    if (marks == nullptr) {
        return false;
    }
    const std::uint32_t pressed = std::exchange(pressed_, 0);
    switch (drag_) {
    case Drag::Pen: {
        pen_.add(inPage(drag_page_, point));
        const int color = marks->color();
        const QVariantList colors = marks->colors();
        inks_.push_back({.page = drag_page_,
                         .points = pen_.points(),
                         .width = static_cast<float>(marks->penWidth()),
                         .color = colors[std::max(color, 0)].value<QColor>(),
                         .edit = marks->edit() + 1});
        marks->draw(drag_page_, pen_.points());
        return true;
    }
    case Drag::NewBox: {
        const float left = std::min(drag_from_.x, drag_right_);
        const float width = std::abs(drag_right_ - drag_from_.x);
        const bool clicked = width < narrow_drag;
        // A click is where the text starts, so the box begins a bit before it.
        const float page = pdf_->pages()[static_cast<std::size_t>(drag_page_)].width;
        const float start = clicked ? drag_from_.x - 3 : left;
        marks->addTextBox(
            drag_page_,
            {.x = start, .y = drag_from_.y - (static_cast<float>(marks->textSize()) * 0.75F)},
            clicked ? std::clamp(page - start, 60.0F, usual_box) : width);
        return true;
    }
    case Drag::LeftHandle:
    case Drag::RightHandle:
        return true;
    default:
        break;
    }
    const PdfAnnotation* const on = marks->find(pressed);
    if (on != nullptr && !moved_) {
        if (pressed_sign_ || on->kind == Kind::Note) {
            marks->openCard(pressed);
        } else if (on->is_mark()) {
            select(caret_, caret_);
            marks->select(pressed);
        } else if (on->kind == Kind::TextBox && was_selected_) {
            marks->typeIn(pressed);
        }
        return true;
    }
    const PdfMarks::Tool tool = marks->tool();
    if (drag_ == Drag::None && dragging_ && moved_ && hasSelection() && tool != PdfMarks::NoTool &&
        tool <= PdfMarks::Strikethrough) {
        markText(tool == PdfMarks::Highlight   ? Kind::Highlight
                 : tool == PdfMarks::Underline ? Kind::Underline
                                               : Kind::Strikethrough);
        return true;
    }
    return drag_ != Drag::None || on != nullptr;
}

// ---------------------------------------------------------------- keyboard

bool PdfView::keyForMark(QKeyEvent* event) {
    PdfMarks* const marks = this->marks();
    if (marks == nullptr) {
        return false;
    }
    if (event->key() == Qt::Key_Escape) {
        return marks->leave();
    }
    if (event->key() == Qt::Key_Menu ||
        (event->key() == Qt::Key_F10 && event->modifiers() == Qt::ShiftModifier)) {
        Q_EMIT menuWanted(QPointF(width() / 2, height() / 3));
        return true;
    }
    const PdfAnnotation* const now = marks->selected();
    if (now == nullptr) {
        return false;
    }
    const float step = event->modifiers().testFlag(Qt::ShiftModifier) ? large_step : usual_step;
    switch (event->key()) {
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        marks->remove();
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        now->kind == Kind::TextBox ? marks->typeIn(now->id) : marks->openCard(now->id);
        return true;
    case Qt::Key_Left:
        marks->nudge(-step, 0);
        break;
    case Qt::Key_Right:
        marks->nudge(step, 0);
        break;
    case Qt::Key_Up:
        marks->nudge(0, -step);
        break;
    case Qt::Key_Down:
        marks->nudge(0, step);
        break;
    default:
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- painting

void PdfView::paintMarks(QSGNode* parent, int first, int last) {
    const PdfMarks* const marks = this->marks();
    if (marks == nullptr) {
        return;
    }
    const double ratio = window()->effectiveDevicePixelRatio();
    const auto page_clip = [&](int page) { return clipped(parent, areaOf(page)); };
    for (const Ink& ink : inks_) {
        if (ink.page >= first && ink.page <= last) {
            add_ink(page_clip(ink.page), ink.points, areaOf(ink.page).topLeft(), perPoint(),
                    double{ink.width}, ink.color, ratio);
        }
    }
    if (drag_ == Drag::Pen && !pen_.points().empty()) {
        add_ink(page_clip(drag_page_), pen_.points(), areaOf(drag_page_).topLeft(), perPoint(),
                marks->penWidth(), marks->colors()[std::max(marks->color(), 0)].value<QColor>(),
                ratio);
    }
    // The sign of a mark that has a note
    for (const PdfAnnotation& each : marks->all()) {
        if (each.page < first || each.page > last) {
            continue;
        }
        const QRectF sign = signOf(each);
        if (sign.isEmpty()) {
            continue;
        }
        const PdfColor color = each.color().value_or(PdfColor::Yellow);
        const PdfRgb paper = pdf_fill(color);
        const PdfRgb ink = pdf_text(color);
        const double s = sign.width() / 24;
        const auto at = [&](double x, double y) { return sign.topLeft() + QPointF(x * s, y * s); };
        const std::array sheet{at(3, 2), at(15, 2), at(21, 8), at(21, 22), at(3, 22)};
        scene::add_polygon(parent, sheet, QColor(paper[0], paper[1], paper[2]), ratio);
        const QColor line(ink[0], ink[1], ink[2]);
        scene::add_line(parent, sheet, 1.8 * s, line, ratio, true);
        for (const double y : {12.0, 17.0}) {
            scene::add_line(parent, std::array{at(7, y), at(17, y)}, 1.8 * s, line, ratio);
        }
    }
    const auto frame = [&](const QRectF& area) {
        const double out = around + (outline / 2);
        scene::add_line(parent, scene::rounded(area.adjusted(-out, -out, out, out), 4), outline,
                        focus_color_, ratio, true);
    };
    if (drag_ == Drag::NewBox) {
        const QPointF origin = areaOf(drag_page_).topLeft();
        const auto [left, right] = std::minmax(drag_from_.x, drag_right_);
        const double high = marks->textSize() * 1.2;
        frame(QRectF(origin +
                         (QPointF(double{left}, double{drag_from_.y} - (high * 0.6)) * perPoint()),
                     QSizeF(double{right - left}, high) * perPoint()));
    }
    const PdfAnnotation* const now = marks->selected();
    if (now == nullptr || now->page < first || now->page > last) {
        return;
    }
    if (now->is_mark()) {
        for (const Pdf::Rect& line : now->lines) {
            frame(scaled(line, areaOf(now->page).topLeft(), perPoint()));
        }
        return;
    }
    const QRectF area = areaOf(*now);
    frame(area);
    if (now->kind == Kind::TextBox && now->can_write && !marks->limit() && !marks->isTyping()) {
        for (const double x : {area.left() - around, area.right() + around}) {
            const QPointF center(x, area.center().y());
            add_circle(parent, center, handle / 2, focus_color_, ratio);
            add_circle(parent, center, (handle / 2) - outline + 0.5, Qt::white, ratio);
        }
    }
}

} // namespace ord
