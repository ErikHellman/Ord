// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "editor_view.h"

#include "startup_trace.h"

#include <QQuickWindow>
#include <QSGClipNode>
#include <QSGRectangleNode>
#include <QSGTextNode>

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace ord {
namespace {

// The scene graph uses 32-bit floats, so the canvas starts again from 0 after this height.
constexpr double tallest_canvas = 200'000;
constexpr double empty_match_width = 2;

struct BlockNode {
    QSGTransformNode* text = nullptr;
    QSGTransformNode* number = nullptr;
    std::size_t line = 0; // that the number shows
    bool current = false;
    bool visible = false;
};

class ViewNode : public QSGNode {
public:
    ViewNode() {
        clip.setIsRectangular(true);
        clip.setGeometry(&clip_geometry);
        for (QSGNode* node :
             {&highlight, static_cast<QSGNode*>(&clip), static_cast<QSGNode*>(&gutter)}) {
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
    std::unordered_map<std::uint64_t, BlockNode> blocks;

    QColor text_color;
    QColor gutter_color;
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
    if (root->text_color != text_color_ || root->gutter_color != gutter_color_ || revision_ == 0) {
        root->text_color = text_color_;
        root->gutter_color = gutter_color_;
        for (const auto& [id, node] : root->blocks) {
            delete node.text;
            delete node.number;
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
    for (std::optional<BlockId> id = top_; id && y - scroll < height(); id = layouts_.next(*id)) {
        last = *id;
        const TextLayouts::Block& block = layouts_.at(*id);
        const double block_height = block.rows() * lineHeight();
        const bool current = id->line == primary_block.line;

        BlockNode& node = root->blocks[block.id];
        if (node.text == nullptr) {
            node.text = text_node(window(), block.layout.get(), text_color_);
            root->text.appendChildNode(node.text);
        }
        node.visible = true;
        place(node.text, 0, y);

        if (node.number != nullptr &&
            (gutter_digits_ == 0 || node.line != id->line || node.current != current)) {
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
                node.number = text_node(window(), &layout, current ? text_color_ : gutter_color_);
                node.line = id->line;
                node.current = current;
                root->gutter.appendChildNode(node.number);
            }
            place(node.number, 0, y);
        }

        const double top = y - scroll;
        if (*id == primary_block && primary.empty() && current_line_color_.alpha() > 0) {
            const QPointF glide = line_glide_.state() == QAbstractAnimation::Running
                                      ? line_glide_.currentValue().toPointF()
                                      : QPointF();
            add_rectangle(window(), &root->highlight, {0, top + glide.y(), width(), block_height},
                          current_line_color_);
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
    std::erase_if(root->blocks, [](const auto& entry) {
        if (!entry.second.visible) {
            delete entry.second.text;
            delete entry.second.number;
        }
        return !entry.second.visible;
    });
    layouts_.keepNear(top_, last);

    if (hasActiveFocus()) {
        QColor color = caret_color_;
        if (blink_.state() == QAbstractAnimation::Running) {
            color.setAlphaF(static_cast<float>(color.alphaF() * blink_.currentValue().toDouble()));
        }
        for (const Caret& caret : carets_) {
            if (layouts_.blockOf(caret.caret) < top_ || layouts_.blockOf(caret.caret) > last) {
                continue;
            }
            auto rect = caretRect(caret);
            if (!rect) {
                continue;
            }
            if (&caret == &primary && caret_glide_.state() == QAbstractAnimation::Running) {
                rect->translate(caret_glide_.currentValue().toPointF());
            }
            add_rectangle(window(), &root->carets, *rect, color);
        }
    }

    if (drawn_revision_.exchange(revision_) == 0) {
        trace::mark("text_in_scene");
    }
    return root;
}

} // namespace ord
