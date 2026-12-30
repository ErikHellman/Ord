// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "page_view.h"

#include "diagram_picture.h"
#include "scene.h"
#include "theme.h"

#include <QClipboard>
#include <QCursor>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQuickWindow>
#include <QSGClipNode>
#include <QSGImageNode>
#include <QStyleHints>
#include <QTextBoundaryFinder>

#include <algorithm>
#include <cmath>
#include <utility>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

constexpr double side_margin = 28;
constexpr double rem = 16;
constexpr double most_rem = 50;
constexpr double lines_per_wheel_step = 3;
constexpr double around_screen = 600; // This part of a long block is ready, too.
constexpr qsizetype longest_node = 20'000;

// One block. All of it stays while it only moves.
class BlockNode : public QSGTransformNode {
public:
    BlockNode() {
        clip.setIsRectangular(true);
        clip.setGeometry(&clip_geometry);
        for (QSGNode* node : {&shapes, &selection, &content, static_cast<QSGNode*>(&clip)}) {
            node->setFlag(OwnedByParent, false);
            appendChildNode(node);
        }
        inner.setFlag(OwnedByParent, false);
        clip.appendChildNode(&inner);
        for (QSGNode* node : {&inner_shapes, &inner_selection, &inner_content}) {
            node->setFlag(OwnedByParent, false);
            inner.appendChildNode(node);
        }
    }
    QSGNode shapes;
    QSGNode selection;
    QSGNode content;
    QSGGeometry clip_geometry{QSGGeometry::defaultAttributes_Point2D(), 4};
    QSGClipNode clip;
    QSGTransformNode inner; // moves if it is wider than its place
    QSGNode inner_shapes;
    QSGNode inner_selection;
    QSGNode inner_content;
    std::uint64_t id = 0;
    std::uint64_t selection_id = 0;
    std::uint64_t zoom_id = 0;
    bool active = false;
    double from = 0; // the part that is ready
    double to = 0;
    bool seen = false;
};

class ViewNode : public QSGNode {
public:
    ViewNode() {
        for (QSGNode* node : {&back, &blocks}) {
            node->setFlag(OwnedByParent, false);
            appendChildNode(node);
        }
    }
    QSGNode back;
    QSGNode blocks;
    std::map<std::size_t, BlockNode*> nodes;
};

void add_picture(QQuickWindow* window, QSGNode* parent, const QImage& image, const QRectF& area) {
    // Not larger than the graphics processor accepts, and not much larger than it shows
    const double ratio = window->effectiveDevicePixelRatio();
    QImage small = image;
    if (image.width() > area.width() * ratio * 2) {
        small = image.scaledToWidth(std::max(1, static_cast<int>(area.width() * ratio)),
                                    Qt::SmoothTransformation);
    }
    QSGImageNode* node = window->createImageNode();
    node->setTexture(window->createTextureFromImage(small));
    node->setOwnsTexture(true);
    node->setFiltering(QSGTexture::Linear);
    node->setRect(area);
    parent->appendChildNode(node);
}

} // namespace

PageView::PageView(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setActiveFocusOnTab(true);
    look_.font = Theme::font();
    if (const Theme* theme = Theme::instance()) {
        connect(theme, &Theme::changed, this, [this] {
            readTheme();
            if (layout_ != nullptr) {
                layout_->setLook(look_);
            }
            update();
        });
    }
    readTheme();
    connect(this, &PageView::lookChanged, this, &PageView::rebuild);
    glide_.setDuration(120);
    glide_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&glide_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        const double now = value.toDouble();
        scrollBy(now - std::exchange(glide_done_, now));
    });
    drag_scroll_.setInterval(16);
    connect(&drag_scroll_, &QTimer::timeout, this, [this] {
        const double over =
            drag_point_.y() < 0 ? drag_point_.y() : std::max(0.0, drag_point_.y() - height());
        if (over != 0) {
            scrollBy(over / 4);
            dragTo(drag_point_);
        }
    });
    triple_.setSingleShot(true);
}

PageView::~PageView() = default;

void PageView::readTheme() {
    const Theme* const instance = Theme::instance();
    std::optional<Theme> usual; // in a test without a theme
    const Theme& theme = instance != nullptr ? *instance : usual.emplace(true);
    look_.dark = theme.isDark();
    look_.paper = theme.surface();
    look_.text = theme.fg();
    look_.muted = theme.fgMuted();
    look_.line = theme.line();
    look_.link = theme.accentInk();
    look_.accent = theme.accent();
    look_.on_accent = theme.accentFg();
    look_.soft = theme.accentSoft();
    look_.code_back = theme.surface2();
    look_.head_back = theme.surface2();
    look_.ok = theme.ok();
    look_.danger = theme.danger();
    look_.syntax.fill(theme.fg());
    const QList<QColor> colors = theme.syntax();
    for (qsizetype i = 0; i < colors.size() && i + 1 < std::ssize(look_.syntax); ++i) {
        look_.syntax.at(static_cast<std::size_t>(i) + 1) = colors[i];
    }
}

void PageView::setPage(PagePreview* page) {
    if (page == page_) {
        return;
    }
    if (page_ != nullptr) {
        page_->disconnect(this);
        page_->pictures().disconnect(this);
    }
    page_ = page;
    if (page != nullptr) {
        connect(page, &PagePreview::contentChanged, this, &PageView::rebuild);
        connect(page, &PagePreview::copyWanted, this, &PageView::copy);
        connect(page, &PagePreview::allWanted, this, &PageView::selectAll);
        connect(page, &Preview::lineWanted, this, &PageView::showLine);
        connect(&page->pictures(), &PagePictures::changed, this, [this](const QString& source) {
            if (layout_ != nullptr) {
                layout_->forget(source);
                hasMoved();
            }
        });
    }
    Q_EMIT lookChanged();
}

void PageView::setTextSize(double size) {
    if (size != look_.size) {
        look_.size = size;
        Q_EMIT lookChanged();
    }
}

void PageView::setCodeFont(const QString& font) {
    if (font != look_.code_font) {
        look_.code_font = font;
        Q_EMIT lookChanged();
    }
}

void PageView::setCodeSize(double size) {
    if (size != look_.code_size) {
        look_.code_size = size;
        Q_EMIT lookChanged();
    }
}

void PageView::setColumnWidth(int width) {
    if (width != column_width_) {
        column_width_ = width;
        Q_EMIT lookChanged();
    }
}

void PageView::componentComplete() {
    QQuickItem::componentComplete();
    rebuild();
}

void PageView::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    if (now.width() != before.width()) {
        rebuild();
    } else if (now.height() != before.height()) {
        hasMoved();
    }
}

void PageView::rebuild() {
    if (!isComponentComplete() || page_ == nullptr || !page_->isReady() || width() <= 0) {
        return;
    }
    const bool same_page = layout_ != nullptr && &layout_->page() == page_->content().get();
    const double room = std::max(100.0, width() - (2 * side_margin));
    const double standard = std::min(room, most_rem * rem * look_.size / 15);
    const double column = column_width_ == 2   ? room
                          : column_width_ == 1 ? std::max(standard, std::floor(width() * 0.75))
                                               : standard;
    layout_ = std::make_unique<PageLayout>(page_->content(), &page_->pictures(), look_,
                                           std::floor(std::min(column, room)), &page_->ticked());
    if (!same_page) {
        anchor_ = caret_ = {};
        shifts_.clear();
        zooms_.clear();
        active_.reset();
        ++selection_id_;
        Q_EMIT selectionChanged();
    }
    showLine(page_->topLine());
}

double PageView::columnLeft() const {
    return layout_ != nullptr ? std::floor((width() - layout_->width()) / 2) : 0;
}

// ---------------------------------------------------------------- places

double PageView::topOf(std::size_t block) const {
    double top = -hidden_;
    for (std::size_t i = first_; i < block; ++i) {
        top += layout_->height(i);
    }
    return top;
}

double PageView::shiftOf(std::size_t block) const {
    const auto found = shifts_.find(block);
    return found != shifts_.end() ? found->second : 0;
}

void PageView::clamp() {
    const std::size_t count = layout_->count();
    if (count == 0) {
        first_ = 0;
        hidden_ = 0;
        return;
    }
    first_ = std::min(first_, count - 1);
    while (hidden_ < 0 && first_ > 0) {
        --first_;
        hidden_ += layout_->block(first_).height;
    }
    hidden_ = std::max(hidden_, 0.0);
    while (first_ + 1 < count && hidden_ >= layout_->block(first_).height) {
        hidden_ -= layout_->block(first_).height;
        ++first_;
    }
    // The end of the page stays at the end of the item.
    double below = -hidden_;
    for (std::size_t i = first_; i < count; ++i) {
        below += layout_->block(i).height;
        if (below >= height()) {
            return;
        }
    }
    double missing = height() - below;
    while (missing > 0) {
        if (hidden_ >= missing) {
            hidden_ -= missing;
            return;
        }
        missing -= hidden_;
        hidden_ = 0;
        if (first_ == 0) {
            return;
        }
        --first_;
        hidden_ = layout_->block(first_).height;
    }
}

void PageView::hasMoved() {
    if (layout_ == nullptr) {
        return;
    }
    clamp();
    if (layout_->count() > 0 && !lined_up_) {
        const auto& blocks = layout_->page().blocks;
        const auto line = static_cast<double>(blocks[first_].line);
        const double next = first_ + 1 < blocks.size()
                                ? std::max(line, static_cast<double>(blocks[first_ + 1].line))
                                : line + 1;
        const double part = hidden_ / std::max(1.0, layout_->height(first_));
        page_->setTopLine(first_ == 0 && hidden_ == 0 ? 0 : line + ((next - line) * part));
    }
    lined_up_ = false;
    hover({});
    update();
    Q_EMIT scrolled();
}

void PageView::showLine(double line) {
    if (layout_ == nullptr || layout_->count() == 0) {
        return;
    }
    const auto& blocks = layout_->page().blocks;
    // Lines of the blocks ascend, but not all blocks know theirs.
    std::size_t found = 0;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        if (static_cast<double>(blocks[i].line) <= line) {
            found = i;
        } else {
            break;
        }
    }
    first_ = found;
    const auto begin = static_cast<double>(blocks[found].line);
    const double next =
        found + 1 < blocks.size() ? static_cast<double>(blocks[found + 1].line) : begin + 1;
    const double part = next > begin ? std::clamp((line - begin) / (next - begin), 0.0, 1.0) : 0;
    hidden_ = line <= 0 ? 0 : layout_->block(found).height * part;
    if (line <= 0) {
        first_ = 0;
    }
    lined_up_ = true; // the line stays exactly as it was asked for
    page_->setTopLine(line);
    hasMoved();
}

bool PageView::showAnchor(const QString& name) {
    if (layout_ == nullptr) {
        return false;
    }
    const QString wanted = QUrl::fromPercentEncoding(name.toUtf8());
    const auto& blocks = layout_->page().blocks;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        if (!blocks[i].anchor.empty() &&
            QString::fromStdString(blocks[i].anchor).compare(wanted, Qt::CaseInsensitive) == 0) {
            Q_EMIT scrolledByUser();
            glide_.stop();
            first_ = i;
            hidden_ = 0;
            hasMoved();
            return true;
        }
    }
    return false;
}

void PageView::scrollBy(double dy) {
    if (layout_ != nullptr) {
        hidden_ += dy;
        hasMoved();
    }
}

double PageView::scrollPosition() const {
    if (layout_ == nullptr) {
        return 0;
    }
    double before = hidden_;
    double all = 0;
    for (std::size_t i = 0; i < layout_->count(); ++i) {
        before += i < first_ ? layout_->height(i) : 0;
        all += layout_->height(i);
    }
    return before / std::max(1.0, all);
}

double PageView::visiblePart() const {
    double all = 0;
    for (std::size_t i = 0; layout_ != nullptr && i < layout_->count(); ++i) {
        all += layout_->height(i);
    }
    return height() / std::max(1.0, all);
}

void PageView::scrollToPart(double position) {
    if (layout_ == nullptr) {
        return;
    }
    Q_EMIT scrolledByUser();
    glide_.stop();
    double all = 0;
    for (std::size_t i = 0; i < layout_->count(); ++i) {
        all += layout_->height(i);
    }
    double left = std::max(0.0, position) * all;
    first_ = 0;
    while (first_ + 1 < layout_->count() && left >= layout_->height(first_)) {
        left -= layout_->height(first_);
        ++first_;
    }
    hidden_ = left;
    hasMoved();
}

std::optional<std::size_t> PageView::blockAt(double y, double* top) const {
    if (layout_ == nullptr || layout_->count() == 0) {
        return {};
    }
    double now = -hidden_;
    for (std::size_t i = first_; i < layout_->count(); ++i) {
        const double next = now + layout_->block(i).height;
        if (y < next || i + 1 == layout_->count()) {
            *top = now;
            return i;
        }
        now = next;
    }
    return {};
}

std::optional<PageView::Place> PageView::placeAt(QPointF point, bool near) const {
    double top = 0;
    const auto index = blockAt(point.y(), &top);
    if (!index) {
        return {};
    }
    const PageLayout::Block& block = layout_->block(*index);
    QPointF inside = point - QPointF(columnLeft(), top);
    std::optional<std::size_t> best;
    double best_distance = 1e9;
    for (std::size_t i = 0; i < block.pieces.size(); ++i) {
        const PageLayout::Piece& piece = block.pieces[i];
        if (!piece.copied) {
            continue;
        }
        const double x = inside.x() + (piece.scrolls ? shiftOf(*index) : 0);
        const double above = piece.at.y() - inside.y();
        const double below = inside.y() - piece.at.y() - piece.height;
        // Cells of a row are beside each other.
        const double left = std::max(0.0, piece.at.x() - x);
        const double distance = (std::max({above, below, 0.0}) * 1000) + left;
        if (distance < best_distance || (distance == best_distance && left == 0 && best &&
                                         piece.at.x() > block.pieces[*best].at.x())) {
            best = i;
            best_distance = distance;
        }
    }
    if (!best || (!near && best_distance > 0)) {
        return {};
    }
    const PageLayout::Piece& piece = block.pieces[*best];
    if (piece.scrolls) {
        inside.rx() += shiftOf(*index);
    }
    const QPointF at = inside - piece.at;
    const QTextLayout& text = layout_->text(*index, *best);
    for (int i = 0; i < text.lineCount(); ++i) {
        const QTextLine line = text.lineAt(i);
        if (at.y() < line.y() + line.height() || i + 1 == text.lineCount()) {
            if (!near && (at.x() < line.naturalTextRect().left() ||
                          at.x() > line.naturalTextRect().right())) {
                return {};
            }
            const auto mode =
                near ? QTextLine::CursorBetweenCharacters : QTextLine::CursorOnCharacter;
            return Place{.block = *index, .piece = *best, .offset = line.xToCursor(at.x(), mode)};
        }
    }
    return Place{.block = *index, .piece = *best, .offset = 0};
}

const PageStyle* PageView::styleAt(QPointF point) const {
    const auto place = placeAt(point, false);
    return place ? layout_->style(place->block, place->piece, place->offset) : nullptr;
}

// ---------------------------------------------------------------- looks

std::pair<qsizetype, qsizetype> PageView::selectedIn(std::size_t block, std::size_t piece) const {
    const Place from = std::min(anchor_, caret_);
    const Place to = std::max(anchor_, caret_);
    const auto here = std::pair(block, piece);
    if (!layout_->block(block).pieces[piece].copied || here < std::pair(from.block, from.piece) ||
        here > std::pair(to.block, to.piece)) {
        return {0, 0};
    }
    const qsizetype size = layout_->block(block).pieces[piece].string.size();
    return {here == std::pair(from.block, from.piece) ? from.offset : 0,
            here == std::pair(to.block, to.piece) ? to.offset : size};
}

QSGNode* PageView::updatePaintNode(QSGNode* old, UpdatePaintNodeData* /*data*/) {
    auto* root = static_cast<ViewNode*>(old);
    if (root == nullptr) {
        root = new ViewNode;
    }
    scene::remove_children(&root->back);
    for (auto& [index, node] : root->nodes) {
        node->seen = false;
    }
    const double ratio = window()->effectiveDevicePixelRatio();
    const auto snap = [ratio](double value) { return std::round(value * ratio) / ratio; };
    const Theme* const theme = Theme::instance();
    const QColor selected = theme != nullptr ? theme->selection() : QColor(Qt::yellow);
    double top = -hidden_;
    std::optional<double> card_from;
    double card_to = 0;
    const std::size_t count = layout_ != nullptr && width() > 0 ? layout_->count() : 0;
    for (std::size_t index = first_; index < count && top < height(); ++index) {
        const PageLayout::Block& block = layout_->block(index);
        if (layout_->page().blocks[index].card) {
            card_from = card_from.value_or(top + block.card_top);
            card_to = top + block.card_bottom;
        }
        BlockNode*& node = root->nodes[index];
        if (node == nullptr) {
            node = new BlockNode;
            root->blocks.appendChildNode(node);
        }
        node->seen = true;
        scene::place(node, snap(columnLeft()), snap(top));
        const double from = std::max(0.0, -top);
        const double to = std::min(block.height, height() - top);
        const auto zoomed = zooms_.find(index);
        const Zoom zoom = zoomed != zooms_.end() ? zoomed->second : Zoom{};
        const bool active = active_ == index && hasActiveFocus();
        const bool fresh = node->id != block.id || node->zoom_id != zoom.id ||
                           node->active != active || from < node->from || to > node->to;
        const bool scrolls = block.content_width > block.area.width() + 1;
        if (fresh) {
            node->id = block.id;
            node->zoom_id = zoom.id;
            node->active = active;
            node->from = std::max(0.0, from - around_screen);
            node->to = std::min(block.height, to + around_screen);
            const auto shown = [node](double y, double height) {
                return y <= node->to && y + height >= node->from;
            };
            for (QSGNode* part :
                 {&node->shapes, &node->content, &node->inner_shapes, &node->inner_content}) {
                scene::remove_children(part);
            }
            const QRectF area = block.area;
            node->clip.setClipRect(area);
            QSGGeometry::updateRectGeometry(&node->clip_geometry, area);
            node->clip.markDirty(QSGNode::DirtyGeometry);
            for (const PageLayout::Shape& shape : block.shapes) {
                if (!shown(shape.rect.top(), shape.rect.height())) {
                    continue;
                }
                QSGNode* const parent =
                    shape.scrolls || (!block.area.isEmpty() && shape.radius == 0 && scrolls &&
                                      block.area.contains(shape.rect))
                        ? &node->inner_shapes
                        : &node->shapes;
                const QRectF& rect = shape.rect;
                if (shape.check) {
                    const std::array points{
                        rect.topLeft() + QPointF(rect.width() * 0.24, rect.height() * 0.53),
                        rect.topLeft() + QPointF(rect.width() * 0.43, rect.height() * 0.71),
                        rect.topLeft() + QPointF(rect.width() * 0.76, rect.height() * 0.32)};
                    scene::add_line(parent, points, 2, shape.fill, ratio);
                    continue;
                }
                if (shape.radius == 0 && shape.border_width == 0) {
                    const double least = 1 / ratio;
                    scene::add_rectangle(window(), parent,
                                         {snap(rect.x()), snap(rect.y()),
                                          rect.width() <= 1 ? least : snap(rect.width()),
                                          rect.height() <= 1 ? least : snap(rect.height())},
                                         shape.fill);
                    continue;
                }
                const std::vector<QPointF> points = scene::rounded(rect, shape.radius);
                scene::add_polygon(parent, points, shape.fill, ratio);
                if (shape.border_width > 0) {
                    const double half = shape.border_width / 2;
                    scene::add_line(parent,
                                    scene::rounded(rect.adjusted(half, half, -half, -half),
                                                   shape.radius - half),
                                    shape.border_width, shape.border, ratio, true);
                }
            }
            if (block.diagram != nullptr) {
                const double scale = block.diagram_scale * zoom.scale;
                const QImage image = diagram_image(*block.diagram, look_, block.area.size(),
                                                   placeOf(block, zoom), scale, ratio);
                add_picture(window(), &node->content, image, block.area);
                if (active) {
                    scene::add_line(&node->content,
                                    scene::rounded(block.area.adjusted(1, 1, -1, -1), 8), 2,
                                    look_.accent, ratio, true);
                }
            }
            for (const PageLayout::Picture& picture : block.pictures) {
                const PagePictures::Entry& entry = page_->pictures().get(picture.source);
                if (!entry.image.isNull() && shown(picture.rect.top(), picture.rect.height())) {
                    add_picture(window(), picture.scrolls ? &node->inner_content : &node->content,
                                entry.image, picture.rect);
                }
            }
            for (std::size_t i = 0; i < block.pieces.size(); ++i) {
                const PageLayout::Piece& piece = block.pieces[i];
                if (piece.string.isEmpty() || piece.string.size() > longest_node ||
                    !shown(piece.at.y(), piece.height)) {
                    continue;
                }
                QSGTransformNode* text =
                    scene::text_node(window(), &layout_->text(index, i), look_.text);
                scene::place(text, snap(piece.at.x()), snap(piece.at.y()));
                (piece.scrolls ? node->inner_content : node->content).appendChildNode(text);
            }
        }
        if (scrolls) {
            scene::place(&node->inner, -snap(shiftOf(index)), 0);
        }
        if (fresh || node->selection_id != selection_id_) {
            node->selection_id = selection_id_;
            scene::remove_children(&node->selection);
            scene::remove_children(&node->inner_selection);
            for (std::size_t i = 0; hasSelection() && i < block.pieces.size(); ++i) {
                const PageLayout::Piece& piece = block.pieces[i];
                if (piece.at.y() > node->to || piece.at.y() + piece.height < node->from) {
                    continue;
                }
                const auto [begin, end] = selectedIn(index, i);
                if (begin >= end) {
                    continue;
                }
                const QTextLayout& text = layout_->text(index, i);
                for (int l = 0; l < text.lineCount(); ++l) {
                    const QTextLine line = text.lineAt(l);
                    const qsizetype a = std::max<qsizetype>(begin, line.textStart());
                    const qsizetype b =
                        std::min<qsizetype>(end, line.textStart() + line.textLength());
                    if (a < b) {
                        const double x1 = line.cursorToX(static_cast<int>(a));
                        const double x2 = line.cursorToX(static_cast<int>(b));
                        scene::add_rectangle(
                            window(), piece.scrolls ? &node->inner_selection : &node->selection,
                            QRectF(std::min(x1, x2), line.y() - 1, std::abs(x2 - x1),
                                   line.height() + 2)
                                .translated(piece.at),
                            selected);
                    }
                }
            }
        }
        top += block.height;
    }
    if (card_from) {
        const QRectF card(columnLeft(), *card_from, layout_->width(), card_to - *card_from);
        scene::add_polygon(&root->back, scene::rounded(card, 12), Qt::white, ratio);
    }
    std::erase_if(root->nodes, [](auto& each) {
        if (!each.second->seen) {
            delete each.second;
            return true;
        }
        return false;
    });
    return root;
}

// ---------------------------------------------------------------- selection

void PageView::select(Place anchor, Place caret) {
    if (anchor != anchor_ || caret != caret_) {
        anchor_ = anchor;
        caret_ = caret;
        ++selection_id_;
        update();
        Q_EMIT selectionChanged();
    }
}

void PageView::selectAll() {
    if (layout_ == nullptr || layout_->count() == 0) {
        return;
    }
    const std::size_t last = layout_->count() - 1;
    const auto& pieces = layout_->block(last).pieces;
    select({}, {.block = last,
                .piece = pieces.empty() ? 0 : pieces.size() - 1,
                .offset = pieces.empty() ? 0 : pieces.back().string.size()});
}

QString PageView::selectedText() const {
    QString all;
    if (layout_ == nullptr || !hasSelection()) {
        return all;
    }
    const Place from = std::min(anchor_, caret_);
    const Place to = std::max(anchor_, caret_);
    for (std::size_t index = from.block; index <= to.block; ++index) {
        const PageLayout::Block& block = layout_->block(index);
        const PageBlock& source = layout_->page().blocks[index];
        if (!all.isEmpty()) {
            all += source.tight ? u"\n"_s : u"\n\n"_s;
        }
        // A number or a point is a part of the text only if its item is there from the begin.
        bool first = true;
        double row = 0;
        for (std::size_t i = 0; i < block.pieces.size(); ++i) {
            const PageLayout::Piece& piece = block.pieces[i];
            if (!piece.copied) {
                continue;
            }
            const auto here = std::pair(index, i);
            if (here < std::pair(from.block, from.piece) || here > std::pair(to.block, to.piece)) {
                continue;
            }
            const auto [begin, end] = selectedIn(index, i);
            if (!first) {
                all += piece.at.y() == row ? u'\t' : u'\n';
            }
            first = false;
            row = piece.at.y();
            all += piece.string.sliced(begin, std::max<qsizetype>(0, end - begin));
        }
    }
    all.replace(QChar::LineSeparator, u'\n');
    all.replace(QChar::Nbsp, u' ');
    return all;
}

QString PageView::spokenText() const {
    QString all;
    if (layout_ == nullptr) {
        return all;
    }
    const Page& page = layout_->page();
    std::int32_t item = -1;
    for (const PageBlock& block : page.blocks) {
        // The number or the point of an item, before its first block
        if (block.container >= 0 && block.container != item) {
            const PageContainer& around =
                page.containers[static_cast<std::size_t>(block.container)];
            if (around.kind == PageContainer::Kind::Item) {
                all += around.task == PageContainer::Task::Done ? tr("Done:") + u' '
                       : around.task == PageContainer::Task::Open
                           ? tr("Not done:") + u' '
                           : QString::fromStdString(around.marker) + u' ';
            }
        }
        item = block.container;
        all += QString::fromStdString(block.text.text);
        for (const std::vector<PageCell>& row : block.rows) {
            for (const PageCell& cell : row) {
                all +=
                    QString::fromStdString(cell.text.text) + (&cell == &row.back() ? u'\n' : u'\t');
            }
        }
        if (!all.isEmpty() && !all.endsWith(u'\n')) {
            all += u'\n';
        }
    }
    all.replace(QChar::LineSeparator, u'\n');
    all.replace(QChar::Nbsp, u' ');
    return all;
}

qsizetype PageView::spokenPlace() const {
    const auto end = static_cast<double>(spokenText().size());
    return static_cast<qsizetype>(scrollPosition() * end);
}

void PageView::copy() const {
    if (hasSelection()) {
        QGuiApplication::clipboard()->setText(selectedText());
    }
}

void PageView::copyCode() const {
    if (layout_ != nullptr && !code_area_.isEmpty() && code_block_ < layout_->count()) {
        QGuiApplication::clipboard()->setText(
            QString::fromStdString(layout_->page().blocks[code_block_].text.text));
    }
}

// ---------------------------------------------------------------- diagrams

std::optional<std::size_t> PageView::diagramAt(QPointF point) const {
    double top = 0;
    const auto index = blockAt(point.y(), &top);
    if (index) {
        const PageLayout::Block& block = layout_->block(*index);
        if (block.diagram != nullptr && block.area.contains(point - QPointF(columnLeft(), top))) {
            return index;
        }
    }
    return {};
}

QPointF PageView::placeOf(const PageLayout::Block& block, const Zoom& zoom) {
    const QSizeF shown = block.area.size() / (block.diagram_scale * zoom.scale);
    const auto place = [](double from, double all, double part) {
        return all <= part ? (all - part) / 2 : std::clamp(from, 0.0, all - part);
    };
    return {place(zoom.from.x(), block.diagram->size.width, shown.width()),
            place(zoom.from.y(), block.diagram->size.height, shown.height())};
}

int PageView::diagramZoom() const {
    if (layout_ == nullptr || code_area_.isEmpty() || code_block_ >= layout_->count()) {
        return 0;
    }
    const PageLayout::Block& block = layout_->block(code_block_);
    const auto found = zooms_.find(code_block_);
    const double zoom = found != zooms_.end() ? found->second.scale : 1;
    return block.diagram == nullptr
               ? 0
               : std::max(1, static_cast<int>(std::lround(block.diagram_scale * zoom * 100)));
}

void PageView::zoomDiagram(std::size_t index, double factor, std::optional<QPointF> at) {
    const PageLayout::Block& block = layout_->block(index);
    Zoom& zoom = zooms_[index];
    zoom.from = placeOf(block, zoom);
    const QPointF inside = at ? *at - QPointF(columnLeft(), topOf(index)) - block.area.topLeft()
                              : QPointF(block.area.width() / 2, block.area.height() / 2);
    const double before = block.diagram_scale * zoom.scale;
    zoom.scale = factor == 0 ? 1 : std::clamp(zoom.scale * factor, 1.0, 12.0);
    const double now = block.diagram_scale * zoom.scale;
    zoom.from += (inside / before) - (inside / now);
    moveDiagram(index, {});
    Q_EMIT hoverChanged();
}

void PageView::zoomDiagram(int step) {
    if (diagramZoom() > 0) {
        zoomDiagram(code_block_, step == 0 ? 0 : step > 0 ? 1.25 : 0.8, {});
    }
}

bool PageView::moveDiagram(std::size_t index, QPointF by) {
    const PageLayout::Block& block = layout_->block(index);
    Zoom& zoom = zooms_[index];
    const QPointF before = placeOf(block, zoom);
    zoom.from = before + (by / (block.diagram_scale * zoom.scale));
    zoom.from = placeOf(block, zoom);
    zoom.id = ++newest_zoom_;
    update();
    return zoom.from != before;
}

bool PageView::diagramKey(int key) {
    if (!active_ || layout_ == nullptr || *active_ >= layout_->count() ||
        layout_->block(*active_).diagram == nullptr) {
        return false;
    }
    constexpr double step = 60;
    switch (key) {
    case Qt::Key_Plus:
    case Qt::Key_Equal:
        zoomDiagram(*active_, 1.25, {});
        return true;
    case Qt::Key_Minus:
        zoomDiagram(*active_, 0.8, {});
        return true;
    case Qt::Key_0:
        zoomDiagram(*active_, 0, {});
        return true;
    case Qt::Key_Left:
        moveDiagram(*active_, {-step, 0});
        return true;
    case Qt::Key_Right:
        moveDiagram(*active_, {step, 0});
        return true;
    case Qt::Key_Up:
        return moveDiagram(*active_, {0, -step});
    case Qt::Key_Down:
        return moveDiagram(*active_, {0, step});
    case Qt::Key_Escape:
        active_.reset();
        update();
        return true;
    default:
        return false;
    }
}

bool PageView::nextDiagram(int step) {
    if (layout_ == nullptr) {
        return false;
    }
    const auto count = static_cast<std::ptrdiff_t>(layout_->count());
    auto at = active_ ? static_cast<std::ptrdiff_t>(*active_) + step
                      : static_cast<std::ptrdiff_t>(first_);
    for (; at >= 0 && at < count; at += step) {
        const auto index = static_cast<std::size_t>(at);
        if (layout_->page().blocks[index].language != "mermaid" ||
            layout_->block(index).diagram == nullptr) {
            continue;
        }
        active_ = index;
        const double top = index < first_ ? -1 : topOf(index);
        if (top < 0 || top + layout_->block(index).height > height()) {
            Q_EMIT scrolledByUser();
            first_ = index;
            hidden_ = 0;
            hasMoved();
        }
        update();
        return true;
    }
    active_.reset();
    update();
    return false;
}

// ---------------------------------------------------------------- input

bool PageView::event(QEvent* event) {
    if (event->type() == QEvent::NativeGesture) {
        auto* gesture = static_cast<QNativeGestureEvent*>(event);
        const auto diagram = diagramAt(gesture->position());
        if (gesture->gestureType() == Qt::ZoomNativeGesture && diagram) {
            zoomDiagram(*diagram, 1 + gesture->value(), gesture->position());
            event->accept();
            return true;
        }
    }
    return QQuickItem::event(event);
}

void PageView::hover(std::optional<QPointF> point) {
    QString link;
    QRectF link_area;
    QRectF code_area;
    Qt::CursorShape cursor = Qt::ArrowCursor;
    double top = 0;
    const auto index = point ? blockAt(point->y(), &top) : std::nullopt;
    if (index) {
        const PageLayout::Block& block = layout_->block(*index);
        const PageBlock& source = layout_->page().blocks[*index];
        const QPointF inside = *point - QPointF(columnLeft(), top);
        if (source.kind == PageBlock::Kind::Code && block.area.contains(inside)) {
            code_area = block.area.translated(columnLeft(), top);
            code_block_ = *index;
        }
        if (block.task && block.task_area.adjusted(-4, -4, 4, 4).contains(inside)) {
            cursor = Qt::PointingHandCursor;
        } else if (const PageStyle* style = styleAt(*point)) {
            if (style->link >= 0) {
                link = QString::fromStdString(
                    layout_->page().links[static_cast<std::size_t>(style->link)].target);
                link_area = QRectF(point->x(), point->y() - 10, 1, 20);
                cursor = Qt::PointingHandCursor;
            } else {
                cursor = Qt::IBeamCursor;
            }
        }
    }
    if (point) {
        setCursor(cursor);
    }
    if (link != link_ || code_area != code_area_) {
        link_area_ = link != link_ ? link_area : link_area_;
        link_ = std::move(link);
        code_area_ = code_area;
        Q_EMIT hoverChanged();
    }
}

void PageView::hoverMoveEvent(QHoverEvent* event) {
    hover(event->position());
}

void PageView::hoverLeaveEvent(QHoverEvent* /*event*/) {
    hover({});
}

void PageView::mousePressEvent(QMouseEvent* event) {
    forceActiveFocus(Qt::MouseFocusReason);
    if (event->button() == Qt::RightButton) {
        Q_EMIT menuWanted(event->position());
        return;
    }
    press_point_ = event->position();
    moved_ = false;
    pressed_link_.reset();
    pressed_task_.reset();
    double top = 0;
    if (const auto index = blockAt(press_point_.y(), &top)) {
        const PageLayout::Block& block = layout_->block(*index);
        const QPointF inside = press_point_ - QPointF(columnLeft(), top);
        if (block.task && block.task_area.adjusted(-4, -4, 4, 4).contains(inside)) {
            pressed_task_ = index;
            return;
        }
    }
    if (const auto diagram = diagramAt(press_point_)) {
        active_ = dragged_ = diagram;
        drag_point_ = press_point_;
        select(caret_, caret_);
        setKeepMouseGrab(true);
        update();
        return;
    }
    active_.reset();
    if (const PageStyle* style = styleAt(press_point_); style != nullptr && style->link >= 0) {
        pressed_link_ = style->link;
    }
    const auto place = placeAt(press_point_, true);
    if (!place) {
        return;
    }
    if (triple_.isActive()) { // the third click takes the whole paragraph
        triple_.stop();
        select({.block = place->block, .piece = place->piece, .offset = 0},
               {.block = place->block,
                .piece = place->piece,
                .offset = layout_->block(place->block).pieces[place->piece].string.size()});
        return;
    }
    select(event->modifiers().testFlag(Qt::ShiftModifier) ? anchor_ : *place, *place);
    dragging_ = true;
    drag_point_ = press_point_;
    setKeepMouseGrab(true);
}

void PageView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (const auto diagram = diagramAt(event->position())) {
        zoomDiagram(*diagram, 0, {});
        return;
    }
    const auto place = placeAt(event->position(), true);
    if (!place) {
        return;
    }
    const QString& string = layout_->block(place->block).pieces[place->piece].string;
    QTextBoundaryFinder words(QTextBoundaryFinder::Word, string);
    words.setPosition(std::min(place->offset + 1, string.size()));
    const qsizetype begin = std::max<qsizetype>(0, words.toPreviousBoundary());
    const qsizetype end = words.toNextBoundary();
    Place from = *place;
    Place to = *place;
    from.offset = begin;
    to.offset = end < 0 ? string.size() : end;
    select(from, to);
    pressed_link_.reset();
    triple_.start(QGuiApplication::styleHints()->mouseDoubleClickInterval());
}

void PageView::dragTo(QPointF point) {
    if (const auto place = placeAt(point, true)) {
        select(anchor_, *place);
    }
}

void PageView::mouseMoveEvent(QMouseEvent* event) {
    if (dragged_) {
        moveDiagram(*dragged_, std::exchange(drag_point_, event->position()) - event->position());
        return;
    }
    if (!dragging_) {
        return;
    }
    drag_point_ = event->position();
    if (!moved_ && (drag_point_ - press_point_).manhattanLength() <
                       QGuiApplication::styleHints()->startDragDistance() / 2.0) {
        return;
    }
    moved_ = true;
    if (!drag_scroll_.isActive()) {
        drag_scroll_.start();
    }
    dragTo(drag_point_);
}

void PageView::mouseReleaseEvent(QMouseEvent* event) {
    const bool moved = moved_;
    mouseUngrabEvent();
    if (moved || layout_ == nullptr) {
        return;
    }
    if (const auto index = std::exchange(pressed_task_, std::nullopt)) {
        if (const auto task = layout_->block(*index).task) {
            page_->tick(*task);
        }
        layout_->forgetBlock(*index);
        update();
    } else if (const auto link = std::exchange(pressed_link_, std::nullopt)) {
        const PageStyle* style = styleAt(event->position());
        if (style != nullptr && style->link == *link) {
            Q_EMIT linkOpened(QString::fromStdString(
                layout_->page().links[static_cast<std::size_t>(*link)].target));
        }
    }
}

void PageView::mouseUngrabEvent() {
    dragged_.reset();
    dragging_ = false;
    moved_ = false;
    drag_scroll_.stop();
    setKeepMouseGrab(false);
}

void PageView::glideBy(double dy) {
    const bool running = glide_.state() == QAbstractAnimation::Running;
    const double left = running ? glide_target_ - glide_done_ : 0;
    glide_target_ = left + dy;
    glide_done_ = 0;
    glide_.stop();
    glide_.setStartValue(0.0);
    glide_.setEndValue(glide_target_);
    glide_.start();
}

void PageView::wheelEvent(QWheelEvent* event) {
    const auto diagram = diagramAt(event->position());
    if (diagram && event->modifiers().testFlag(Qt::ControlModifier)) {
        zoomDiagram(*diagram, std::pow(1.2, event->angleDelta().y() / 120.0), event->position());
        return;
    }
    if (event->modifiers().testFlag(Qt::ControlModifier) || layout_ == nullptr) {
        event->ignore(); // zoom, in the window
        return;
    }
    const bool fine = !event->pixelDelta().isNull();
    const double step = lines_per_wheel_step * look_.size * 1.55;
    QPointF delta = fine ? QPointF(event->pixelDelta()) : QPointF(event->angleDelta()) / 120 * step;
    if (event->modifiers().testFlag(Qt::ShiftModifier) && delta.x() == 0) {
        delta = {delta.y(), 0};
    }
    if (diagram && zooms_.contains(*diagram) && zooms_[*diagram].scale > 1 &&
        moveDiagram(*diagram, -delta)) {
        return;
    }
    if (std::abs(delta.x()) > std::abs(delta.y())) {
        double top = 0;
        const auto index = blockAt(event->position().y(), &top);
        if (index) {
            const PageLayout::Block& block = layout_->block(*index);
            const double most = std::max(0.0, block.content_width - block.area.width());
            shifts_[*index] = std::clamp(shiftOf(*index) - delta.x(), 0.0, most);
            update();
        }
        return;
    }
    Q_EMIT scrolledByUser();
    if (fine) {
        glide_.stop();
        scrollBy(-delta.y());
    } else if (delta.y() != 0) {
        glideBy(-delta.y());
    }
}

void PageView::keyPressEvent(QKeyEvent* event) {
    if (diagramKey(event->key()) || (event->key() == Qt::Key_Tab && nextDiagram(1)) ||
        (event->key() == Qt::Key_Backtab && active_ && nextDiagram(-1))) {
        return;
    }
    const double line = look_.size * 1.55 * 2;
    const double all = 1e9;
    double by = 0;
    switch (event->key()) {
    case Qt::Key_Down:
        by = line;
        break;
    case Qt::Key_Up:
        by = -line;
        break;
    case Qt::Key_PageDown:
        by = height() * 0.9;
        break;
    case Qt::Key_PageUp:
        by = -height() * 0.9;
        break;
    case Qt::Key_Space:
        by = height() * (event->modifiers().testFlag(Qt::ShiftModifier) ? -0.9 : 0.9);
        break;
    case Qt::Key_Home:
        by = -all;
        break;
    case Qt::Key_End:
        by = all;
        break;
    default:
        event->ignore();
        return;
    }
    Q_EMIT scrolledByUser();
    if (std::abs(by) == all) {
        glide_.stop();
        if (layout_ != nullptr && layout_->count() > 0) {
            first_ = by < 0 ? 0 : layout_->count() - 1;
            hidden_ = by < 0 ? 0 : layout_->block(first_).height;
            hasMoved();
        }
    } else {
        glideBy(by);
    }
}

} // namespace ord
