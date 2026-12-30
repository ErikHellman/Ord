// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "editor_view.h"

#include "git_file.h"
#include "startup_trace.h"

#include <QPainter>
#include <QQuickWindow>
#include <QSGClipNode>
#include <QSGImageNode>
#include <QSGRectangleNode>
#include <QSGTextNode>
#include <QSGTexture>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <unordered_map>

namespace ord {
namespace {

// The scene graph uses 32-bit floats, so the canvas starts again from 0 after this height.
constexpr double tallest_canvas = 200'000;
constexpr double empty_match_width = 2;
constexpr double mark_width = 3;

struct BlockNode {
    QSGTransformNode* text = nullptr;
    QSGTransformNode* number = nullptr;
    QSGTransformNode* blame = nullptr;
    QString blame_label;
    std::size_t line = 0; // that the number shows
    QColor color;
    bool visible = false;
};

class ViewNode : public QSGNode {
public:
    ViewNode() {
        clip.setIsRectangular(true);
        clip.setGeometry(&clip_geometry);
        for (QSGNode* node :
             {&highlight, static_cast<QSGNode*>(&clip), static_cast<QSGNode*>(&gutter), &marks}) {
            node->setFlag(OwnedByParent, false);
            appendChildNode(node);
        }
        for (QSGNode* node : {&matches, &selection, static_cast<QSGNode*>(&text), &carets}) {
            node->setFlag(OwnedByParent, false);
            clip.appendChildNode(node);
        }
    }

    QSGNode highlight;
    QSGGeometry clip_geometry{QSGGeometry::defaultAttributes_Point2D(), 4};
    QSGClipNode clip; // keeps text that is scrolled to the side off the line numbers
    QSGNode matches;
    QSGNode selection;
    QSGTransformNode text; // holds the scroll position
    QSGNode carets;
    QSGTransformNode gutter; // the same, without the horizontal part
    QSGNode marks;           // of changed lines
    std::unordered_map<std::uint64_t, BlockNode> blocks;

    QColor text_color;
    QColor gutter_color;

    // Pictures for folding
    struct Pictures {
        std::unique_ptr<QSGTexture> open;    // an arrow down
        std::unique_ptr<QSGTexture> hovered; // the same, under the pointer
        std::unique_ptr<QSGTexture> folded;  // an arrow to the right
        std::unique_ptr<QSGTexture> badge;
        QColor weak;
        QColor ink;
        QColor fill;
        double ratio = 0;
    } pictures;
};

QMatrix4x4 translation(double x, double y) {
    QMatrix4x4 matrix;
    matrix.translate(static_cast<float>(x), static_cast<float>(y));
    return matrix;
}

void place(QSGTransformNode* node, double x, double y) {
    if (const QMatrix4x4 matrix = translation(x, y); node->matrix() != matrix) {
        node->setMatrix(matrix);
    }
}

void remove_children(QSGNode* node) {
    while (QSGNode* child = node->firstChild()) {
        delete child;
    }
}

void add_rectangle(QQuickWindow* window, QSGNode* parent, const QRectF& rect, const QColor& color) {
    QSGRectangleNode* node = window->createRectangleNode();
    node->setRect(rect);
    node->setColor(color);
    parent->appendChildNode(node);
}

void add_frame(QQuickWindow* window, QSGNode* parent, const QRectF& rect, const QColor& color) {
    constexpr double line = 1;
    add_rectangle(window, parent, {rect.left(), rect.top(), rect.width(), line}, color);
    add_rectangle(window, parent, {rect.left(), rect.bottom() - line, rect.width(), line}, color);
    add_rectangle(window, parent,
                  {rect.left(), rect.top() + line, line, rect.height() - (2 * line)}, color);
    add_rectangle(window, parent,
                  {rect.right() - line, rect.top() + line, line, rect.height() - (2 * line)},
                  color);
}

std::unique_ptr<QSGTexture> picture(QQuickWindow* window, QSizeF size, double ratio,
                                    const std::function<void(QPainter&)>& draw) {
    QImage image((size * ratio).toSize(), QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(ratio);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    draw(painter);
    painter.end();
    return std::unique_ptr<QSGTexture>(window->createTextureFromImage(image));
}

constexpr QSizeF arrow_size(10, 10);
constexpr QSizeF badge_size(22, 12);

std::unique_ptr<QSGTexture> arrow(QQuickWindow* window, double ratio, const QColor& color,
                                  bool down) {
    return picture(window, arrow_size, ratio, [&](QPainter& painter) {
        painter.setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const std::array<QPointF, 3> points =
            down ? std::array<QPointF, 3>{QPointF(2, 3.5), QPointF(5, 6.5), QPointF(8, 3.5)}
                 : std::array<QPointF, 3>{QPointF(3.5, 2), QPointF(6.5, 5), QPointF(3.5, 8)};
        painter.drawPolyline(points.data(), 3);
    });
}

void add_picture(QQuickWindow* window, QSGNode* parent, QSGTexture* texture, const QRectF& rect) {
    QSGImageNode* node = window->createImageNode();
    node->setTexture(texture);
    node->setOwnsTexture(false);
    node->setRect(rect);
    node->setFiltering(QSGTexture::Linear);
    parent->appendChildNode(node);
}

QSGTransformNode* text_node(QQuickWindow* window, QTextLayout* layout, const QColor& color) {
    auto* transform = new QSGTransformNode;
    QSGTextNode* text = window->createTextNode();
    text->setColor(color);
    text->setRenderType(static_cast<QSGTextNode::RenderType>(QQuickWindow::textRenderType()));
    text->addTextLayout({}, layout);
    transform->appendChildNode(text);
    return transform;
}

} // namespace

QSGNode* EditorView::updatePaintNode(QSGNode* old, UpdatePaintNodeData* /*data*/) {
    // Runs on the render thread while the GUI thread waits.
    auto* root = static_cast<ViewNode*>(old);
    if (root == nullptr) {
        root = new ViewNode;
    }
    remove_children(&root->highlight);
    remove_children(&root->matches);
    remove_children(&root->selection);
    remove_children(&root->carets);
    remove_children(&root->marks);
    if (root->text_color != text_color_ || root->gutter_color != gutter_color_ || revision_ == 0) {
        root->text_color = text_color_;
        root->gutter_color = gutter_color_;
        for (const auto& [id, node] : root->blocks) {
            delete node.text;
            delete node.number;
            delete node.blame;
        }
        root->blocks.clear();
    }
    if (revision_ == 0) { // no document yet
        return root;
    }

    if (std::abs(top_canvas_) > tallest_canvas) {
        top_canvas_ = 0;
    }
    const double ratio = window()->effectiveDevicePixelRatio();
    const auto snap = [ratio](double value) { return std::round(value * ratio) / ratio; };
    const double left = gutter_width_ - snap(scroll_x_);
    const double scroll = snap(top_canvas_ + top_hidden_);
    place(&root->text, left, -scroll);
    place(&root->gutter, 0, -scroll);
    const QRectF text_area(gutter_width_, 0, std::max(0.0, width() - gutter_width_), height());
    if (root->clip.clipRect() != text_area) {
        root->clip.setClipRect(text_area);
        QSGGeometry::updateRectGeometry(&root->clip_geometry, text_area);
        root->clip.markDirty(QSGNode::DirtyGeometry);
    }

    const Caret& primary = carets_[primary_];
    const BlockId primary_block = rowOf(primary).block;
    for (auto& [id, node] : root->blocks) {
        node.visible = false;
    }

    BlockId last = top_;
    double y = top_canvas_;
    auto selected = carets_.begin();
    static const std::vector<Match> no_matches;
    const std::vector<Match>& matches = search_ != nullptr ? search_->matches() : no_matches;
    auto match = std::ranges::lower_bound(matches, layouts_.at(top_).begin, {}, &Match::end);
    const bool folds = canFold();
    ViewNode::Pictures& pictures = root->pictures;
    if (folds && (pictures.ratio != ratio || pictures.weak != gutter_color_ ||
                  pictures.ink != caret_line_color_ || pictures.fill != match_color_)) {
        const auto badge = [this](QPainter& painter) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(match_color_);
            painter.drawRoundedRect(QRectF({}, badge_size), 6, 6);
            painter.setBrush(caret_line_color_);
            for (const double x : {6.0, 11.0, 16.0}) {
                painter.drawEllipse(QPointF(x, 6), 1.3, 1.3);
            }
        };
        pictures.open = arrow(window(), ratio, gutter_color_, true);
        pictures.hovered = arrow(window(), ratio, caret_line_color_, true);
        pictures.folded = arrow(window(), ratio, caret_line_color_, false);
        pictures.badge = picture(window(), badge_size, ratio, badge);
        pictures.weak = gutter_color_;
        pictures.ink = caret_line_color_;
        pictures.fill = match_color_;
        pictures.ratio = ratio;
    }
    struct Bar {
        const LineChange* change;
        double top;
        double bottom;
    };
    std::vector<Bar> bars;
    std::vector<double> wedges;
    static const std::vector<LineChange> no_changes;
    const std::vector<LineChange>& changes =
        change_marks_ && git_ != nullptr ? git_->changes() : no_changes;
    auto change = std::ranges::lower_bound(changes, top_.line, {}, &LineChange::end);
    for (std::optional<BlockId> id = top_; id && y - scroll < height(); id = layouts_.next(*id)) {
        last = *id;
        const TextLayouts::Block& block = layouts_.at(*id);
        const double block_height = block.rows() * lineHeight();
        // The other carets have a band that is weaker.
        const bool main_line = id->line == primary_block.line;
        const auto first_caret = std::ranges::lower_bound(carets_, block.begin, {}, &Caret::caret);
        const bool other_line = carets_.size() > 1 && !main_line && first_caret != carets_.end() &&
                                first_caret->caret <= block.end;
        const QColor number_color = main_line    ? text_color_
                                    : other_line ? caret_line_color_
                                                 : gutter_color_;

        BlockNode& node = root->blocks[block.id];
        if (node.text == nullptr) {
            node.text = text_node(window(), block.layout.get(), text_color_);
            root->text.appendChildNode(node.text);
        }
        node.visible = true;
        place(node.text, 0, y);

        if (node.number != nullptr &&
            (gutter_digits_ == 0 || node.line != id->line || node.color != number_color)) {
            delete node.number;
            node.number = nullptr;
        }
        if (gutter_digits_ > 0 && id->part == 0) {
            if (node.number == nullptr) {
                const QString number = QString::number(id->line + 1);
                QTextLayout layout(number, font_);
                layout.beginLayout();
                QTextLine line = layout.createLine();
                line.setLineWidth(gutter_width_);
                const auto free = static_cast<double>(gutter_digits_ + 1 - number.size());
                line.setPosition(
                    QPointF(free * layouts_.characterWidth(), layouts_.baseline() - line.ascent()));
                layout.endLayout();
                node.number = text_node(window(), &layout, number_color);
                node.line = id->line;
                node.color = number_color;
                root->gutter.appendChildNode(node.number);
            }
            place(node.number, blame_width_, y);
        }
        const QString label = blame_width_ > 0 && id->part == 0 ? blameLabel(id->line) : QString();
        if (node.blame_label != label) {
            delete node.blame;
            node.blame = nullptr;
            node.blame_label = label;
        }
        if (!label.isEmpty()) {
            if (node.blame == nullptr) {
                QTextLayout layout(label, font_);
                layout.beginLayout();
                QTextLine line = layout.createLine();
                line.setLineWidth(blame_width_);
                line.setPosition(
                    QPointF(layouts_.characterWidth(), layouts_.baseline() - line.ascent()));
                layout.endLayout();
                node.blame = text_node(window(), &layout, gutter_color_);
                root->gutter.appendChildNode(node.blame);
            }
            place(node.blame, 0, y);
        }

        const double top = y - scroll;
        if (folds && id->part == 0) {
            const bool is_folded = layouts_.folded().at(id->line) != nullptr;
            const bool hovered = hovered_row_line_ == static_cast<int>(id->line);
            if (is_folded || (hovered_row_line_ >= 0 &&
                              std::ranges::binary_search(foldable(), id->line, {}, &Fold::first))) {
                const std::unique_ptr<QSGTexture>& sign = is_folded ? pictures.folded
                                                          : hovered ? pictures.hovered
                                                                    : pictures.open;
                add_picture(window(), &root->marks, sign.get(),
                            {QPointF(snap(arrowLeft() + 2),
                                     snap(y - scroll + ((lineHeight() - arrow_size.height()) / 2))),
                             arrow_size});
            }
            if (is_folded) {
                add_picture(window(), &root->matches, pictures.badge.get(),
                            badgeRect(*id, y - scroll));
            }
        }
        for (; change != changes.end() && change->begin <= id->line; ++change) {
            if (change->kind() == LineChange::Kind::Deleted) {
                if (change->begin == id->line && id->part == 0) {
                    wedges.push_back(top);
                }
            } else if (id->line < change->end) {
                if (bars.empty() || bars.back().change != &*change) {
                    bars.push_back({.change = &*change, .top = top, .bottom = top});
                }
                bars.back().bottom = top + block_height;
                break;
            }
        }
        const auto band = [&](const QColor& color, double strength, double dy = 0) {
            QColor weaker = color;
            weaker.setAlphaF(static_cast<float>(color.alphaF() * strength));
            add_rectangle(window(), &root->highlight, {0, top + dy, width(), block_height}, weaker);
        };
        if (const double pulse = pulseOf(line_pulse_);
            pulse > 0 && pulse_line_ >= block.begin && pulse_line_ <= block.end) {
            band(match_color_, pulse);
        }
        if (other_line && first_caret->empty()) {
            band(current_line_color_, 0.6);
        }
        if (*id == primary_block && primary.empty() && current_line_color_.alpha() > 0) {
            const QPointF glide = line_glide_.state() == QAbstractAnimation::Running
                                      ? line_glide_.currentValue().toPointF()
                                      : QPointF();
            band(current_line_color_, 1, glide.y());
        }

        // Calls `draw` with the rectangle of each row that has a part of this text.
        const auto for_rows = [&](std::size_t begin, std::size_t end, bool with_line_break,
                                  const auto& draw) {
            const int from = layouts_.columnOf(*id, begin);
            const int to = layouts_.columnOf(*id, end);
            const bool line_break = with_line_break && end > block.end;
            for (int row = 0; row < block.rows(); ++row) {
                const QTextLine line = block.layout->lineAt(row);
                const int first = line.textStart();
                const int behind = first + line.textLength();
                const bool last_row = row + 1 == block.rows();
                if (to < first || from > behind ||
                    (to == first && from < to && !(line_break && last_row)) ||
                    (from == behind && !last_row)) {
                    continue;
                }
                const double x = from <= first ? 0 : line.cursorToX(from);
                double right = to < behind ? line.cursorToX(to) : line.cursorToX(behind);
                if (with_line_break && (to > behind || (line_break && last_row))) {
                    right += lineHeight() * 0.3; // shows that the line break is selected
                }
                draw(QRectF(snap(left + x), top + (row * lineHeight()), right - x, lineHeight()));
            }
        };

        while (selected != carets_.end() && selected->end() < block.begin) {
            ++selected;
        }
        for (auto caret = selected; caret != carets_.end() && caret->begin() <= block.end;
             ++caret) {
            if (!caret->empty()) {
                for_rows(caret->begin(), caret->end(), true, [&](const QRectF& rect) {
                    if (rect.width() > 0) {
                        add_rectangle(window(), &root->selection, rect, selection_color_);
                    }
                });
            }
        }

        if (const double pulse = pulseOf(bracket_pulse_); pulse > 0 && bracket_) {
            for (const std::size_t at : {bracket_->bracket, bracket_->match}) {
                if (at < block.begin || at >= block.end) {
                    continue;
                }
                QColor fill = match_color_;
                QColor edge = match_border_color_;
                fill.setAlphaF(static_cast<float>(fill.alphaF() * pulse));
                edge.setAlphaF(static_cast<float>(edge.alphaF() * pulse));
                for_rows(at, at + 1, false, [&](const QRectF& rect) {
                    add_rectangle(window(), &root->matches, rect.adjusted(-1, 0, 1, 0), fill);
                    add_frame(window(), &root->matches, rect.adjusted(-1, 0, 1, 0), edge);
                });
            }
        }

        while (match != matches.end() && match->end < block.begin) {
            ++match;
        }
        for (auto shown = match; shown != matches.end() && shown->begin <= block.end; ++shown) {
            const bool is_current =
                search_->current() == static_cast<std::size_t>(shown - matches.begin());
            for_rows(shown->begin, shown->end, false, [&](QRectF rect) {
                rect.setWidth(std::max(rect.width(), empty_match_width));
                if (!is_current) {
                    add_rectangle(window(), &root->matches, rect, match_color_);
                    return;
                }
                add_rectangle(window(), &root->matches, rect.adjusted(-1.5, 0, 1.5, 0),
                              match_border_color_);
                add_rectangle(window(), &root->matches, rect.adjusted(0, 1.5, 0, -1.5),
                              selection_color_);
            });
        }
        y += block_height;
    }
    if (change != changes.end() && change->begin == text().line_count() &&
        last == layouts_.blockOf(text().size())) {
        wedges.push_back(y - scroll); // the last lines are gone
    }
    const double mark_left =
        snap(gutter_width_ - (line_numbers_ ? layouts_.characterWidth() * 0.9 : 7));
    for (const Bar& bar : bars) {
        const QRectF rect(mark_left, bar.top, mark_width, bar.bottom - bar.top);
        if (bar.change->kind() == LineChange::Kind::Added) {
            add_rectangle(window(), &root->marks, rect, added_color_);
        } else { // with round ends, and a gap at each end
            add_rectangle(window(), &root->marks, rect.adjusted(1, 2, -1, -2), changed_color_);
            add_rectangle(window(), &root->marks, rect.adjusted(0, 3, 0, -3), changed_color_);
        }
    }
    for (const double at : wedges) {
        constexpr double size = 4;
        const double step = 1 / ratio;
        for (double dy = -size; dy < size; dy += step) {
            add_rectangle(window(), &root->marks,
                          {mark_left, snap(at + dy), (size - std::abs(dy)) * 1.5, step},
                          deleted_color_);
        }
    }
    std::erase_if(root->blocks, [](const auto& entry) {
        if (!entry.second.visible) {
            delete entry.second.text;
            delete entry.second.number;
            delete entry.second.blame;
        }
        return !entry.second.visible;
    });
    layouts_.keepNear(top_, last);

    if (drop_place_) {
        if (const auto rect = caretRect(Caret{{.anchor = *drop_place_, .caret = *drop_place_}})) {
            add_rectangle(window(), &root->carets, *rect, caret_color_);
        }
    }
    if (hasActiveFocus()) {
        double strength = 1;
        if (blink_.state() == QAbstractAnimation::Running) {
            strength = blink_.currentValue().toDouble();
        }
        const auto faded = [this](double by) {
            QColor color = caret_color_;
            color.setAlphaF(static_cast<float>(color.alphaF() * by));
            return color;
        };
        drawn_carets_.clear();
        for (const Caret& caret : carets_) {
            if (layouts_.blockOf(caret.caret) < top_ || layouts_.blockOf(caret.caret) > last) {
                continue;
            }
            auto rect = caretRect(caret);
            if (!rect) {
                continue;
            }
            drawn_carets_.push_back(*rect);
            const bool main = &caret == &primary;
            if (main && caret_glide_.state() == QAbstractAnimation::Running) {
                rect->translate(caret_glide_.currentValue().toPointF());
            } else if (!main && caret.caret == new_caret_ &&
                       new_caret_glide_.state() == QAbstractAnimation::Running) {
                rect->translate(new_caret_glide_.currentValue().toPointF());
            }
            if (main && motion_ > 0) { // a soft glow
                for (const auto& [size, part] :
                     {std::pair(3.0, 0.05), std::pair(2.0, 0.07), std::pair(1.0, 0.12)}) {
                    add_rectangle(window(), &root->carets, rect->adjusted(-size, -size, size, size),
                                  faded(strength * part));
                }
            }
            add_rectangle(window(), &root->carets, *rect, faded(strength));
        }
        for (const QRectF& gone : gone_carets_) {
            if (const double left_over = pulseOf(caret_fade_); left_over > 0) {
                add_rectangle(window(), &root->carets, gone, faded(left_over));
            }
        }
    }

    if (drawn_revision_.exchange(revision_) == 0) {
        trace::mark("text_in_scene");
    }
    return root;
}

} // namespace ord
