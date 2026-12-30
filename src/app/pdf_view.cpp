// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "pdf_view.h"

#include "scene.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QNativeGestureEvent>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QStyleHints>
#include <QTextBoundaryFinder>

#include <algorithm>
#include <cmath>
#include <utility>

namespace ord {

namespace {

constexpr double gap = 12;    // between two pages, and at the top
constexpr double margin = 14; // at the sides
constexpr double least_zoom = 0.1;
constexpr double most_zoom = 12;
constexpr int tile_width = 2048; // in pixels of the device
constexpr int tile_height = 1024;
constexpr std::size_t most_bytes = std::size_t{96} * 1024 * 1024; // of all tiles
constexpr std::size_t most_texts = 24;
constexpr double wheel_step = 70;

QRectF scaled(const Pdf::Rect& area, QPointF origin, double scale) {
    return {origin.x() + (double{area.left} * scale), origin.y() + (double{area.top} * scale),
            double{area.right - area.left} * scale, double{area.bottom - area.top} * scale};
}

class ViewNode : public QSGNode {
public:
    ViewNode() {
        for (QSGNode* part : {&pages, &tiles, &marks}) {
            part->setFlag(OwnedByParent, false);
            appendChildNode(part);
        }
    }
    ~ViewNode() override {
        removeAllChildNodes();
        tiles.removeAllChildNodes();
        qDeleteAll(kept);
    }
    ViewNode(const ViewNode&) = delete;
    ViewNode& operator=(const ViewNode&) = delete;

    void drop(QSGNode* tile) {
        if (tile->parent() != nullptr) {
            tiles.removeChildNode(tile);
        }
        std::erase(kept, tile);
        delete tile;
    }

    std::vector<QSGNode*> kept; // all tiles, also those out of sight, which have no parent
    QSGNode pages;              // white, with an edge
    QSGNode tiles;
    QSGNode marks;
};

} // namespace

PdfView::PdfView(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setActiveFocusOnTab(true);
    connect(this, &PdfView::lookChanged, this, &QQuickItem::update);
    glide_.setDuration(120);
    glide_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&glide_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        const double now = value.toDouble();
        scrollBy(0, now - std::exchange(glide_done_, now));
    });
    drag_scroll_.setInterval(16);
    connect(&drag_scroll_, &QTimer::timeout, this, [this] {
        const double over =
            drag_point_.y() < 0 ? drag_point_.y() : std::max(0.0, drag_point_.y() - height());
        if (over != 0) {
            scrollBy(0, over / 4);
            dragTo(drag_point_);
        }
    });
    triple_.setSingleShot(true);
    settle_.setSingleShot(true);
    settle_.setInterval(90);
    connect(&settle_, &QTimer::timeout, this, &PdfView::pump);
}

PdfView::~PdfView() = default;

void PdfView::setViewer(PdfViewer* viewer) {
    if (viewer == viewer_) {
        return;
    }
    if (viewer_ != nullptr) {
        viewer_->disconnect(this);
        viewer_->find()->disconnect(this);
        if (marks() != nullptr) {
            marks()->disconnect(this);
        }
    }
    viewer_ = viewer;
    background_.stop();
    rendering_.reset();
    pdf_.reset();
    if (viewer != nullptr) {
        connect(viewer, &PdfViewer::changed, this, &PdfView::measure);
        connect(viewer, &PdfViewer::placeWanted, this, [this] {
            glide_.stop();
            at_ = viewer_->position();
            hasMoved();
        });
        connect(viewer, &PdfViewer::zoomWanted, this, [this](double factor) {
            if (factor == 0) {
                fit();
            } else {
                zoomAt(QPointF(width() / 2, height() / 2), factor);
            }
        });
        connect(viewer, &PdfViewer::copyWanted, this, &PdfView::copy);
        connect(viewer, &PdfViewer::allWanted, this, [this] {
            if (viewer_->mayCopy()) {
                select({}, {.page = viewer_->pages(), .character = 0});
            }
        });
        connect(viewer, &PdfViewer::annotated, this, &PdfView::takeEdits);
        if (PdfMarks* const marks = viewer->marks()) {
            connect(marks, &PdfMarks::changed, this, [this] {
                Q_EMIT writingMoved();
                update();
            });
            connect(marks, &PdfMarks::markWanted, this, &PdfView::markText);
            connect(marks, &PdfMarks::typingEnds, this, [this](int page, const Pdf::Rect& area) {
                typed_page_ = page;
                typed_edit_ = this->marks()->edit() + 1;
                typed_area_ =
                    QRectF(QPointF(area.left, area.top), QPointF(area.right, area.bottom));
            });
            connect(marks, &PdfMarks::placeWanted, this, [this] {
                if (const PdfAnnotation* const now = this->marks()->selected();
                    now != nullptr && pdf_ != nullptr) {
                    showArea(areaOf(*now));
                }
            });
        }
        connect(viewer->find(), &PdfFind::matchesChanged, this, &QQuickItem::update);
        connect(viewer->find(), &PdfFind::matchWanted, this, &PdfView::showMatch);
    }
    measure();
    Q_EMIT viewerChanged();
}

// ---------------------------------------------------------------- places

void PdfView::measure() {
    if (viewer_ == nullptr || !viewer_->isReady() || viewer_->pdf() == pdf_) {
        return;
    }
    if (viewer_->file_number() == file_ && pdf_ != nullptr) {
        return; // the same file, and takeEdits() knows the rest
    }
    pdf_ = viewer_->pdf();
    file_ = viewer_->file_number();
    inks_.clear();
    typed_page_ = -1;
    background_.stop();
    rendering_.reset();
    reading_ = false;
    texts_.clear();
    anchor_ = caret_ = {};
    tops_.clear();
    double top = 0;
    widest_ = 1;
    for (const Pdf::Size& size : pdf_->pages()) {
        tops_.push_back(top);
        top += double{size.height};
        widest_ = std::max(widest_, double{size.width});
    }
    tops_.push_back(top);
    at_ = viewer_->position();
    hasMoved();
}

double PdfView::fitting() const {
    return std::max(1.0, width() - (2 * margin)) / widest_;
}

double PdfView::perPoint() const {
    return fitting() * at_.zoom;
}

double PdfView::topOf(int page) const {
    return gap + (tops_[static_cast<std::size_t>(page)] * perPoint()) + (page * gap);
}

double PdfView::heightOfAll() const {
    return tops_.size() < 2 ? 0 : topOf(static_cast<int>(tops_.size()) - 1) + bottom_inset_;
}

double PdfView::top() const {
    // The space above a page belongs to it.
    return tops_.size() < 2 ? 0 : topOf(at_.page) - gap + (at_.top * perPoint());
}

int PdfView::pageAt(double y) const {
    const int count = static_cast<int>(tops_.size()) - 1;
    int low = 0;
    int high = count - 1;
    while (low < high) {
        const int middle = (low + high + 1) / 2;
        (topOf(middle) <= y ? low : high) = topOf(middle) <= y ? middle : middle - 1;
    }
    return low;
}

QRectF PdfView::areaOf(int page) const {
    const Pdf::Size& size = pdf_->pages()[static_cast<std::size_t>(page)];
    const double now = perPoint();
    const double wide = double{size.width} * now;
    const double all = widest_ * now;
    // All pages have their middle in one line.
    const double left =
        all <= width() ? (width() - wide) / 2 : ((all - wide) / 2) + margin - at_.left;
    return {left, topOf(page) - top(), wide, double{size.height} * now};
}

void PdfView::setTop(double y) {
    y = std::clamp(y, 0.0, std::max(0.0, heightOfAll() - height()));
    at_.page = pageAt(y + gap);
    at_.top = (y + gap - topOf(at_.page)) / perPoint();
}

void PdfView::hasMoved() {
    if (pdf_ == nullptr || !isComponentComplete() || width() <= 0) {
        return;
    }
    at_.page = std::clamp(at_.page, 0, static_cast<int>(tops_.size()) - 2);
    setTop(top());
    at_.left =
        std::clamp(at_.left, 0.0, std::max(0.0, (widest_ * perPoint()) + (2 * margin) - width()));
    // The page with the most room, for the usual case that is the one in the upper half
    viewer_->moveTo(at_, pageAt(top() + (height() * 0.4)));
    hover({});
    pump();
    update();
    Q_EMIT scrolled();
}

void PdfView::scrollBy(double dx, double dy) {
    if (pdf_ != nullptr) {
        at_.left += dx;
        setTop(top() + dy);
        hasMoved();
    }
}

double PdfView::scrollPosition() const {
    return top() / std::max(1.0, heightOfAll());
}

double PdfView::visiblePart() const {
    return height() / std::max(1.0, heightOfAll());
}

void PdfView::scrollToPart(double position) {
    if (pdf_ != nullptr) {
        Q_EMIT scrolledByUser();
        glide_.stop();
        setTop(position * heightOfAll());
        hasMoved();
    }
}

// Of the size that the page has on paper
QString PdfView::zoomText() const {
    return QStringLiteral("%1 %").arg(std::lround(perPoint() * 72 / 96 * 100));
}

void PdfView::zoomAt(QPointF point, double factor) {
    if (pdf_ == nullptr) {
        return;
    }
    glide_.stop();
    // What is below the pointer stays there.
    const int page = pageAt(top() + point.y());
    const QRectF before = areaOf(page);
    const QPointF inside((point.x() - before.left()) / before.width(),
                         (point.y() - before.top()) / before.height());
    double zoom = std::clamp(at_.zoom * factor, least_zoom, most_zoom);
    if (std::abs(zoom - 1) < 0.02) {
        zoom = 1;
    }
    at_.zoom = zoom;
    const QRectF after = areaOf(page);
    at_.left += after.left() + (inside.x() * after.width()) - point.x();
    setTop(topOf(page) + (inside.y() * after.height()) - point.y());
    settle_.start();
    hasMoved();
}

void PdfView::fit() {
    if (pdf_ != nullptr && at_.zoom != 1) {
        zoomAt(QPointF(width() / 2, height() / 2), 1 / at_.zoom);
    }
}

void PdfView::showMatch() {
    const PdfFind* const find = viewer_->find();
    if (find->current() < 0 || pdf_ == nullptr) {
        return;
    }
    const PdfMatch& match = find->matches()[static_cast<std::size_t>(find->current())];
    if (match.areas.empty()) {
        return;
    }
    showArea(scaled(match.areas.front(), areaOf(match.range.page).topLeft(), perPoint()));
}

void PdfView::showArea(const QRectF& area) {
    glide_.stop();
    if (area.top() < 70 || area.bottom() > height() - bottom_inset_ - 20) {
        setTop(top() + area.center().y() - (height() * 0.4));
    }
    if (area.left() < margin || area.right() > width() - margin) {
        at_.left += area.center().x() - (width() / 2);
    }
    hasMoved();
    update();
}

// ---------------------------------------------------------------- pages

int PdfView::deviceScale() const {
    const double ratio = window() != nullptr ? window()->effectiveDevicePixelRatio() : 1;
    return static_cast<int>(std::lround(perPoint() * ratio * 1000));
}

std::vector<PdfView::Key> PdfView::wanted() const {
    std::vector<Key> keys;
    if (pdf_ == nullptr || width() <= 0 || height() <= 0) {
        return keys;
    }
    const int device = deviceScale();
    const double ratio = device / 1000.0 / perPoint(); // pixels of the device for one here
    const auto add = [&](double from, double to) {
        for (int page = pageAt(top() + from);
             page < static_cast<int>(tops_.size()) - 1 && topOf(page) - top() < to; ++page) {
            const QRectF area = areaOf(page);
            const QRectF part = area.intersected(QRectF(0, from, width(), to - from));
            if (part.isEmpty()) {
                continue;
            }
            const auto index = [&](double at, int size) {
                return static_cast<int>(std::floor(std::max(0.0, at) * ratio / size));
            };
            for (int row = index(part.top() - area.top(), tile_height);
                 row <= index(part.bottom() - area.top() - 0.01, tile_height); ++row) {
                for (int column = index(part.left() - area.left(), tile_width);
                     column <= index(part.right() - area.left() - 0.01, tile_width); ++column) {
                    const Key key{.page = page, .scale = device, .column = column, .row = row};
                    if (!std::ranges::contains(keys, key)) {
                        keys.push_back(key);
                    }
                }
            }
        }
    };
    add(0, height());
    add(height(), height() * 1.8); // before the user gets there
    return keys;
}

bool PdfView::isSharp() const {
    return pdf_ != nullptr && viewer_ != nullptr && !rendering_ &&
           std::ranges::all_of(wanted(), [this](const Key& key) {
               return std::ranges::any_of(
                   tiles_, [&](const Tile& tile) { return tile.key == key && isRight(tile); });
           });
}

bool PdfView::isRight(const Tile& tile) const {
    return tile.file == file_ && tile.edit == viewer_->editOf(tile.key.page);
}

void PdfView::pump() {
    if (pdf_ == nullptr || viewer_ == nullptr || settle_.isActive() || !isVisible()) {
        return;
    }
    const std::vector<Key> keys = wanted();
    if (rendering_) {
        if (std::ranges::contains(keys, *rendering_)) {
            return;
        }
        background_.stop();
        rendering_.reset();
    }
    if (reading_) {
        return;
    }
    for (const Key& key : keys) {
        const auto found = std::ranges::find_if(
            tiles_, [&](const Tile& tile) { return tile.key == key && isRight(tile); });
        if (found != tiles_.end()) {
            tiles_.splice(tiles_.end(), tiles_, found);
            continue;
        }
        const Pdf::Size& size = pdf_->pages()[static_cast<std::size_t>(key.page)];
        const double device = key.scale / 1000.0;
        const int x = key.column * tile_width;
        const int y = key.row * tile_height;
        const int wide = std::min(tile_width, static_cast<int>(double{size.width} * device) - x);
        const int high = std::min(tile_height, static_cast<int>(double{size.height} * device) - y);
        if (wide <= 0 || high <= 0) {
            continue;
        }
        rendering_ = key;
        background_.run(
            this,
            [pdf = pdf_, key, device, x, y, wide, high](const std::stop_token& stop) {
                auto part = std::make_unique<Pdf::Image>(
                    pdf->render(key.page, device, x, y, wide, high, stop));
                if (part->pixels.empty()) {
                    return QImage();
                }
                const uchar* const pixels = part->pixels.data();
                Pdf::Image* const owner = part.release();
                return QImage(
                    pixels, wide, high, wide * qsizetype{4}, QImage::Format_RGB32,
                    [](void* each) { delete static_cast<Pdf::Image*>(each); }, owner);
            },
            [this, key, edit = viewer_->editOf(key.page)](const QImage& image) {
                rendering_.reset();
                if (!image.isNull()) {
                    // The one from before the last change of the page
                    std::erase_if(tiles_, [&](const Tile& tile) {
                        if (tile.key != key || tile.file != file_) {
                            return false;
                        }
                        if (tile.node != nullptr) {
                            dropped_.push_back(tile.node);
                        }
                        return true;
                    });
                    tiles_.push_back({.key = key,
                                      .file = file_,
                                      .edit = edit,
                                      .image = image,
                                      .bytes = static_cast<std::size_t>(image.sizeInBytes())});
                    std::size_t all = 0;
                    for (const Tile& tile : tiles_) {
                        all += tile.bytes;
                    }
                    while (all > most_bytes && tiles_.size() > 1) {
                        all -= tiles_.front().bytes;
                        if (tiles_.front().node != nullptr) {
                            dropped_.push_back(tiles_.front().node);
                        }
                        tiles_.pop_front();
                    }
                    dropShown();
                    update();
                }
                pump();
            });
        return;
    }
    for (int page = pageAt(top());
         page < static_cast<int>(tops_.size()) - 1 && topOf(page) - top() < height(); ++page) {
        if (texts_.contains(page)) {
            continue;
        }
        reading_ = true;
        background_.run(
            this, [pdf = pdf_, page](const std::stop_token& /*stop*/) { return pdf->text(page); },
            [this, page](std::shared_ptr<const Pdf::Text> text) {
                reading_ = false;
                if (texts_.size() >= most_texts) { // the farthest one
                    const auto far = std::ranges::max_element(texts_, {}, [page](const auto& each) {
                        return std::abs(each.first - page);
                    });
                    texts_.erase(far);
                }
                texts_[page] = std::move(text);
                update();
                pump();
            });
        return;
    }
}

std::shared_ptr<const Pdf::Text> PdfView::textOf(int page) const {
    const auto found = texts_.find(page);
    return found != texts_.end() ? found->second : nullptr;
}

QString PdfView::spokenText() const {
    const auto text = viewer_ != nullptr ? textOf(viewer_->currentPage() - 1) : nullptr;
    return text != nullptr ? QString::fromStdString(text->text) : QString();
}

QSGNode* PdfView::updatePaintNode(QSGNode* old, UpdatePaintNodeData* /*data*/) {
    auto* root = static_cast<ViewNode*>(old);
    if (root == nullptr) {
        root = new ViewNode;
        dropped_.clear(); // they went with the scene
        std::erase_if(tiles_, [](const Tile& tile) { return tile.image.isNull(); });
        for (Tile& tile : tiles_) {
            tile.node = nullptr;
        }
        QMetaObject::invokeMethod(this, &PdfView::pump, Qt::QueuedConnection);
    }
    for (QSGNode* node : std::exchange(dropped_, {})) {
        root->drop(node);
    }
    scene::remove_children(&root->pages);
    scene::remove_children(&root->marks);
    root->tiles.removeAllChildNodes();
    if (pdf_ == nullptr) {
        return root;
    }
    const double ratio = window()->effectiveDevicePixelRatio();
    const auto snap = [ratio](double value) { return std::round(value * ratio) / ratio; };
    const int count = static_cast<int>(tops_.size()) - 1;
    const int first = pageAt(top());
    int last = first;
    for (int page = first; page < count && topOf(page) - top() < height(); ++page) {
        last = page;
        const QRectF area = areaOf(page);
        const QRectF even(snap(area.left()), snap(area.top()), snap(area.width()),
                          snap(area.height()));
        const double line = 1 / ratio;
        scene::add_rectangle(window(), &root->pages, even.adjusted(-line, -line, line, line),
                             line_color_);
        scene::add_rectangle(window(), &root->pages, even, Qt::white);
    }

    // The sharp ones are above the others, and the newest of those above the older ones.
    const int device = deviceScale();
    const auto place = [&](Tile& tile) {
        const QRectF area = areaOf(tile.key.page);
        const double size = perPoint() * 1000 / tile.key.scale; // of a pixel of the tile
        const QSize pixels = tile.image.isNull()
                                 ? static_cast<QSGImageNode*>(tile.node)->texture()->textureSize()
                                 : tile.image.size();
        const QRectF there(snap(area.left()) + (tile.key.column * tile_width * size),
                           snap(area.top()) + (tile.key.row * tile_height * size),
                           pixels.width() * size, pixels.height() * size);
        if (tile.key.page < first || tile.key.page > last ||
            !there.intersects(QRectF(0, 0, width(), height()))) {
            return;
        }
        auto* node = static_cast<QSGImageNode*>(tile.node);
        if (node == nullptr) {
            node = window()->createImageNode();
            node->setOwnsTexture(true);
            node->setFlag(QSGNode::OwnedByParent, false);
            node->setTexture(window()->createTextureFromImage(tile.image));
            root->kept.push_back(node);
            tile.node = node;
            tile.image = {};
        }
        node->setFiltering(tile.key.scale == device ? QSGTexture::Nearest : QSGTexture::Linear);
        node->setRect(there);
        root->tiles.appendChildNode(node);
    };
    for (Tile& tile : tiles_) {
        if (tile.key.scale != device || tile.file != file_) {
            place(tile);
        }
    }
    for (Tile& tile : tiles_) {
        if (tile.key.scale == device && tile.file == file_) {
            place(tile);
        }
    }
    paintMarks(&root->marks, first, last);

    const auto mark = [&](int page, const std::vector<Pdf::Rect>& areas, const QColor& color) {
        const QPointF origin = areaOf(page).topLeft();
        for (const Pdf::Rect& area : areas) {
            scene::add_rectangle(window(), &root->marks, scaled(area, origin, perPoint()), color);
        }
    };
    const PdfFind* const find = viewer_ != nullptr ? viewer_->find() : nullptr;
    if (find != nullptr && !find->matches().empty()) {
        const auto page_of = [](const PdfMatch& match) { return match.range.page; };
        const auto& matches = find->matches();
        for (auto match = std::ranges::lower_bound(matches, first, {}, page_of);
             match != matches.end() && match->range.page <= last; ++match) {
            const bool current = match - matches.begin() == find->current();
            mark(match->range.page, match->areas, current ? current_match_color_ : match_color_);
        }
    }
    const auto [from, to] = std::minmax(anchor_, caret_);
    for (int page = std::max(first, from.page); page <= std::min(last, to.page); ++page) {
        if (const auto text = textOf(page); text != nullptr && from != to) {
            mark(page,
                 pdf_areas(*text, page == from.page ? from.character : 0,
                           page == to.page ? to.character : static_cast<int>(text->areas.size())),
                 selection_color_);
        }
    }
    return root;
}

// ---------------------------------------------------------------- select

std::optional<PdfView::Place> PdfView::placeAt(QPointF point) const {
    if (pdf_ == nullptr) {
        return std::nullopt;
    }
    const int page = pageAt(top() + point.y());
    const auto text = textOf(page);
    if (text == nullptr) {
        return std::nullopt;
    }
    const QPointF inside = (point - areaOf(page).topLeft()) / perPoint();
    // The nearest character. A line counts more than a place in it.
    double least = 1e18;
    int nearest = 0;
    for (std::size_t i = 0; i < text->areas.size(); ++i) {
        const Pdf::Rect& area = text->areas[i];
        if (area.isEmpty()) {
            continue;
        }
        const auto outside = [](double value, double low, double high) {
            return value < low ? low - value : value > high ? value - high : 0;
        };
        const double distance = (outside(inside.y(), double{area.top}, double{area.bottom}) * 8) +
                                outside(inside.x(), double{area.left}, double{area.right});
        if (distance < least) {
            least = distance;
            nearest =
                static_cast<int>(i) + (inside.x() > double{area.left + area.right} / 2 ? 1 : 0);
        }
    }
    return Place{.page = page, .character = nearest};
}

void PdfView::select(Place anchor, Place caret) {
    if (anchor != anchor_ || caret != caret_) {
        anchor_ = anchor;
        caret_ = caret;
        if (marks() != nullptr) {
            marks()->setTextSelected(anchor_ != caret_);
        }
        update();
    }
}

void PdfView::copy() {
    if (pdf_ == nullptr) {
        return;
    }
    if (!pdf_->may_copy()) {
        Q_EMIT copyRefused();
        return;
    }
    const auto [from, to] = std::minmax(anchor_, caret_);
    if (from == to) {
        return;
    }
    copying_.run(
        this,
        [pdf = pdf_, from, to](const std::stop_token& stop) {
            std::string all;
            const int last = std::min(to.page, static_cast<int>(pdf->pages().size()) - 1);
            for (int page = from.page; page <= last && !stop.stop_requested(); ++page) {
                const auto text = pdf->text(page);
                const auto offset = [&](int character) {
                    const auto at = static_cast<std::size_t>(std::max(character, 0));
                    return at < text->begins.size() ? std::size_t{text->begins[at]}
                                                    : text->text.size();
                };
                const std::size_t begin = page == from.page ? offset(from.character) : 0;
                const std::size_t end = page == to.page ? offset(to.character) : text->text.size();
                if (!all.empty() && !all.ends_with('\n')) {
                    all += '\n';
                }
                all += text->text.substr(begin, end - std::min(begin, end));
            }
            return QString::fromStdString(all);
        },
        [](const QString& text) {
            if (!text.isEmpty()) {
                QGuiApplication::clipboard()->setText(text);
            }
        });
}

const Pdf::Link* PdfView::linkAt(QPointF point, int* page) const {
    if (pdf_ == nullptr) {
        return nullptr;
    }
    *page = pageAt(top() + point.y());
    const auto text = textOf(*page);
    if (text == nullptr) {
        return nullptr;
    }
    const QPointF inside = (point - areaOf(*page).topLeft()) / perPoint();
    const auto found = std::ranges::find_if(text->links, [&](const Pdf::Link& link) {
        return link.area.contains(static_cast<float>(inside.x()), static_cast<float>(inside.y()));
    });
    return found != text->links.end() ? &*found : nullptr;
}

void PdfView::hover(std::optional<QPointF> point) {
    int page = 0;
    const Pdf::Link* const link = point ? linkAt(*point, &page) : nullptr;
    const QString target = link == nullptr   ? QString()
                           : link->page >= 0 ? tr("Page %1").arg(link->page + 1)
                                             : QString::fromStdString(link->target);
    const QRectF area =
        link != nullptr ? scaled(link->area, areaOf(page).topLeft(), perPoint()) : QRectF();
    if (point) {
        const auto text = textOf(pageAt(top() + point->y()));
        const bool on_text =
            pdf_ != nullptr && pdf_->may_copy() && text != nullptr &&
            std::ranges::any_of(text->areas, [&](const Pdf::Rect& each) {
                return scaled(each, areaOf(pageAt(top() + point->y())).topLeft(), perPoint())
                    .contains(*point);
            });
        const auto on_mark = cursorAt(*point);
        setCursor(on_mark           ? *on_mark
                  : link != nullptr ? Qt::PointingHandCursor
                  : on_text         ? Qt::IBeamCursor
                                    : Qt::ArrowCursor);
    }
    if (target != link_ || area != link_area_) {
        link_ = target;
        link_area_ = area;
        Q_EMIT hoverChanged();
    }
}

// ---------------------------------------------------------------- events

void PdfView::componentComplete() {
    QQuickItem::componentComplete();
    measure();
    hasMoved();
}

void PdfView::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size()) {
        if (now.width() != before.width() && before.width() > 0) {
            settle_.start();
        }
        hasMoved();
    }
}

void PdfView::itemChange(ItemChange change, const ItemChangeData& data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemDevicePixelRatioHasChanged || change == ItemVisibleHasChanged) {
        pump();
    }
}

bool PdfView::event(QEvent* event) {
    if (event->type() == QEvent::NativeGesture) {
        auto* gesture = static_cast<QNativeGestureEvent*>(event);
        if (gesture->gestureType() == Qt::ZoomNativeGesture) {
            zoomAt(gesture->position(), 1 + gesture->value());
            event->accept();
            return true;
        }
    }
    return QQuickItem::event(event);
}

void PdfView::keyPressEvent(QKeyEvent* event) {
    if (keyForMark(event)) {
        return;
    }
    const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
    double by = 0;
    switch (event->key()) {
    case Qt::Key_Down:
        by = 50;
        break;
    case Qt::Key_Up:
        by = -50;
        break;
    case Qt::Key_PageDown:
        by = height() * 0.9;
        break;
    case Qt::Key_PageUp:
        by = -height() * 0.9;
        break;
    case Qt::Key_Space:
        by = height() * (shift ? -0.9 : 0.9);
        break;
    case Qt::Key_Home:
        scrollToPart(0);
        return;
    case Qt::Key_End:
        scrollToPart(1);
        return;
    case Qt::Key_Left:
    case Qt::Key_Right:
        if (at_.zoom > 1) {
            scrollBy(event->key() == Qt::Key_Left ? -60 : 60, 0);
        } else if (viewer_ != nullptr) {
            viewer_->show(viewer_->currentPage() - 1 + (event->key() == Qt::Key_Left ? -1 : 1), 0);
        }
        return;
    default:
        event->ignore();
        return;
    }
    Q_EMIT scrolledByUser();
    glideBy(by);
}

void PdfView::glideBy(double dy) {
    const bool running = glide_.state() == QAbstractAnimation::Running;
    const double left = running ? glide_target_ - glide_done_ : 0;
    glide_target_ = left + dy;
    glide_done_ = 0;
    glide_.stop();
    glide_.setStartValue(0.0);
    glide_.setEndValue(glide_target_);
    glide_.start();
}

void PdfView::wheelEvent(QWheelEvent* event) {
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        zoomAt(event->position(), std::pow(1.2, event->angleDelta().y() / 120.0));
        return;
    }
    const bool fine = !event->pixelDelta().isNull();
    QPointF delta =
        fine ? QPointF(event->pixelDelta()) : QPointF(event->angleDelta()) / 120 * wheel_step;
    if (event->modifiers().testFlag(Qt::ShiftModifier) && delta.x() == 0) {
        delta = {delta.y(), 0};
    }
    Q_EMIT scrolledByUser();
    if (fine) {
        glide_.stop();
        scrollBy(-delta.x(), -delta.y());
    } else {
        if (delta.x() != 0) {
            scrollBy(-delta.x(), 0);
        }
        if (delta.y() != 0) {
            glideBy(-delta.y());
        }
    }
}

void PdfView::mousePressEvent(QMouseEvent* event) {
    forceActiveFocus(Qt::MouseFocusReason);
    if (event->button() == Qt::RightButton) {
        Q_EMIT menuWanted(event->position());
        return;
    }
    press_point_ = event->position();
    moved_ = false;
    if (pressMark(press_point_)) {
        setKeepMouseGrab(true);
        return;
    }
    int page = 0;
    const Pdf::Link* const link = linkAt(press_point_, &page);
    pressed_link_ = link != nullptr ? std::optional(*link) : std::nullopt;
    const auto place = placeAt(press_point_);
    if (!place || !pdf_->may_copy()) {
        return;
    }
    if (triple_.isActive()) { // the third click takes the line
        triple_.stop();
        const auto text = textOf(place->page);
        const auto offset = [&](int character) {
            const auto at = static_cast<std::size_t>(character);
            return at < text->begins.size() ? std::size_t{text->begins[at]} : text->text.size();
        };
        int begin = place->character;
        while (begin > 0 && text->text[offset(begin - 1)] != '\n') {
            --begin;
        }
        int end = place->character;
        while (offset(end) < text->text.size() && text->text[offset(end)] != '\n') {
            ++end;
        }
        select({.page = place->page, .character = begin}, {.page = place->page, .character = end});
        return;
    }
    select(event->modifiers().testFlag(Qt::ShiftModifier) ? anchor_ : *place, *place);
    dragging_ = true;
    drag_point_ = press_point_;
    setKeepMouseGrab(true);
}

void PdfView::dragTo(QPointF point) {
    if (const auto place = placeAt(point)) {
        select(anchor_, *place);
    }
}

void PdfView::mouseMoveEvent(QMouseEvent* event) {
    if ((event->position() - press_point_).manhattanLength() >
        QGuiApplication::styleHints()->startDragDistance()) {
        moved_ = true;
    }
    if (moveMark(event->position())) {
        return;
    }
    if (dragging_ && moved_) {
        drag_point_ = event->position();
        dragTo(drag_point_);
        const bool outside = drag_point_.y() < 0 || drag_point_.y() > height();
        if (outside != drag_scroll_.isActive()) {
            outside ? drag_scroll_.start() : drag_scroll_.stop();
        }
    }
}

void PdfView::mouseUngrabEvent() {
    dragging_ = false;
    swallow_ = false;
    pressed_ = 0;
    if (std::exchange(drag_, Drag::None) != Drag::None) {
        pen_ = {};
        if (marks() != nullptr) {
            marks()->endDrag();
        }
        update();
    }
    drag_scroll_.stop();
    setKeepMouseGrab(false);
}

void PdfView::mouseReleaseEvent(QMouseEvent* event) {
    const bool moved = moved_;
    if (releaseMark(event->position())) {
        mouseUngrabEvent();
        return;
    }
    mouseUngrabEvent();
    const auto link = std::exchange(pressed_link_, std::nullopt);
    int page = 0;
    if (moved || !link || linkAt(event->position(), &page) == nullptr) {
        return;
    }
    if (link->page >= 0) {
        viewer_->show(link->page, double{link->top});
    } else {
        Q_EMIT linkOpened(QString::fromStdString(link->target));
    }
}

void PdfView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (marks() != nullptr &&
        (marks()->tool() > PdfMarks::Strikethrough || annotationAt(event->position()).id != 0)) {
        mousePressEvent(event); // two clicks
        return;
    }
    const auto place = placeAt(event->position());
    if (!place || !pdf_->may_copy()) {
        return;
    }
    const auto text = textOf(place->page);
    // Words of the line, with one unit for each character
    QString units;
    for (const std::uint32_t begin : text->begins) {
        const auto first = static_cast<unsigned char>(text->text[begin]);
        units += first < 0x80 ? QChar(char16_t{first}) : u'a';
    }
    QTextBoundaryFinder words(QTextBoundaryFinder::Word, units);
    words.setPosition(std::min<qsizetype>(place->character + 1, units.size()));
    const auto begin = static_cast<int>(std::max<qsizetype>(0, words.toPreviousBoundary()));
    const auto end = static_cast<int>(words.toNextBoundary());
    select({.page = place->page, .character = begin},
           {.page = place->page, .character = end < 0 ? static_cast<int>(units.size()) : end});
    pressed_link_.reset();
    triple_.start(QGuiApplication::styleHints()->mouseDoubleClickInterval());
}

void PdfView::hoverMoveEvent(QHoverEvent* event) {
    hover(event->position());
}

void PdfView::hoverLeaveEvent(QHoverEvent* /*event*/) {
    hover({});
}

} // namespace ord
