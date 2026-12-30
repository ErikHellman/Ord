// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "picture.h"

#include "core/animated_png.h"
#include "core/file_kind.h"
#include "scene.h"

#include <QColorSpace>
#include <QCoreApplication>
#include <QFile>
#include <QImageReader>
#include <QKeyEvent>
#include <QLocale>
#include <QPainter>
#include <QPointer>
#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGImageNode>
#include <QSGTextureMaterial>

#include <algorithm>
#include <cmath>
#include <utility>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

constexpr int most_megabytes = 1024;       // of one decoded picture
constexpr double most_pixels = 64'000'000; // a larger one gets smaller
constexpr qint64 largest_animated_png = 256'000'000;
constexpr int shortest_frame_ms = 20; // a file with less means "as fast as you like"
constexpr int usual_frame_ms = 100;
constexpr int tile_size = 4096;
constexpr double largest_zoom = 64;
constexpr double sharp_pixels_from = 4; // from this zoom each pixel is a square
constexpr int checker = 8;
constexpr double wheel_zoom = 1.2;
constexpr double key_step = 60;

int delay_of(int ms) {
    return ms < shortest_frame_ms ? usual_frame_ms : ms;
}

} // namespace

// ---------------------------------------------------------------- picture

QString Picture::dimensions() const {
    const QLocale locale = [] {
        QLocale plain;
        plain.setNumberOptions(QLocale::OmitGroupSeparator);
        return plain;
    }();
    return size_.isEmpty() ? QString()
                           : u"%1 × %2"_s.arg(locale.toString(size_.width(), 'g', 6),
                                              locale.toString(size_.height(), 'g', 6));
}

void Picture::setImage(const QImage& image, const QSizeF& size) {
    if (size != size_ && !zoom) {
        center = QPointF(size.width() / 2, size.height() / 2);
    }
    image_ = image;
    size_ = size;
    detail_ = {};
    Q_EMIT changed();
}

void Picture::setDetail(const Detail& detail) {
    detail_ = detail;
    Q_EMIT detailChanged();
}

// ---------------------------------------------------------------- file

class FilePicture::Reader {
public:
    explicit Reader(const QString& file) : file_(file) {}

    std::optional<Frame> next() {
        if (!opened_) {
            opened_ = true;
            return first();
        }
        return png_ ? nextOfPng(*png_) : nextOfReader();
    }
    QSize size() const { return size_; }

private:
    static Frame failure(const QString& reason) {
        return {.image = {}, .format = {}, .error = reason};
    }

    std::optional<Frame> first() {
        QFile file(file_);
        if (!file.open(QIODevice::ReadOnly)) {
            return failure(file.errorString());
        }
        const QByteArray begin = file.peek(file_kind_bytes);
        const std::string_view format =
            picture_format({begin.constData(), static_cast<std::size_t>(begin.size())});
        format_ = QByteArray(format.data(), static_cast<qsizetype>(format.size()));
        if (format == "png" && file.size() < largest_animated_png) {
            const QByteArray all = file.readAll();
            png_ = read_animated_png({all.constData(), static_cast<std::size_t>(all.size())});
            if (png_ && static_cast<double>(png_->width) * png_->height <= most_pixels) {
                size_ = QSize(static_cast<int>(png_->width), static_cast<int>(png_->height));
                canvas_ = QImage(size_, QImage::Format_ARGB32_Premultiplied);
                canvas_.fill(Qt::transparent);
                if (auto frame = nextOfPng(*png_); frame && !frame->image.isNull()) {
                    return frame;
                }
            }
            png_.reset();
        }
        return start();
    }

    // Only the reader for the format of the first bytes runs. Others would start programs.
    std::optional<Frame> start() {
        reader_ = std::make_unique<QImageReader>(file_, format_);
        reader_->setAutoDetectImageFormat(false);
        reader_->setAutoTransform(true);
        reader_->setAllocationLimit(most_megabytes);
        const QSize size = reader_->size();
        if (size.isValid()) {
            const double pixels = static_cast<double>(size.width()) * size.height();
            if (pixels > most_pixels) {
                reader_->setScaledSize(size * std::sqrt(most_pixels / pixels));
            }
        }
        animated_ = reader_->supportsAnimation();
        std::optional<Frame> frame = nextOfReader();
        if (!frame) {
            return failure(reader_->errorString());
        }
        const bool turned =
            reader_->transformation().testFlag(QImageIOHandler::TransformationRotate90);
        size_ = !size.isValid() ? frame->image.size() : turned ? size.transposed() : size;
        return frame;
    }

    std::optional<Frame> nextOfReader() {
        QImage image;
        if (reader_ == nullptr || !reader_->read(&image)) {
            // The file begins again, if it has had more than one frame.
            if (reader_ == nullptr || shown_ < 2) {
                return {};
            }
            shown_ = 0;
            const int plays = reader_->loopCount();
            if (plays >= 0 && ++played_ > plays) {
                return {};
            }
            return start();
        }
        ++shown_;
        return finish(image, animated_ ? delay_of(reader_->nextImageDelay()) : -1);
    }

    std::optional<Frame> nextOfPng(const AnimatedPng& png) {
        if (at_ == png.frames.size()) {
            at_ = 0;
            ++played_;
            if ((png.plays != 0 && std::cmp_greater_equal(played_, png.plays)) ||
                png.frames.size() == 1) {
                return {};
            }
            canvas_.fill(Qt::transparent);
        }
        const AnimatedPng::Frame& frame = png.frames[at_++];
        const QImage part = QImage::fromData(
            QByteArrayView(frame.png.data(), static_cast<qsizetype>(frame.png.size())), "png");
        if (part.isNull()) {
            return {};
        }
        const QRect area(static_cast<int>(frame.x), static_cast<int>(frame.y),
                         static_cast<int>(frame.width), static_cast<int>(frame.height));
        const QImage before =
            frame.after == AnimatedPng::Frame::After::Restore ? canvas_.copy() : QImage();
        {
            QPainter painter(&canvas_);
            painter.setCompositionMode(frame.blend ? QPainter::CompositionMode_SourceOver
                                                   : QPainter::CompositionMode_Source);
            painter.drawImage(area.topLeft(), part);
        }
        Frame shown = finish(canvas_.copy(), delay_of(frame.delay_ms));
        if (frame.after == AnimatedPng::Frame::After::Restore) {
            canvas_ = before;
        } else if (frame.after == AnimatedPng::Frame::After::Clear) {
            QPainter painter(&canvas_);
            painter.setCompositionMode(QPainter::CompositionMode_Clear);
            painter.fillRect(area, Qt::transparent);
        }
        return shown;
    }

    Frame finish(QImage image, int delay) const {
        const QColorSpace screen(QColorSpace::SRgb);
        if (image.colorSpace().isValid() && image.colorSpace() != screen) {
            image.convertToColorSpace(screen);
        }
        image.setDevicePixelRatio(1);
        // The form that goes to the graphics card without another copy
        image.convertTo(image.hasAlphaChannel() ? QImage::Format_RGBA8888_Premultiplied
                                                : QImage::Format_RGBX8888);
        return {.image = std::move(image),
                .format = QString::fromLatin1(format_),
                .error = {},
                .delay_ms = delay};
    }

    QString file_;
    QByteArray format_;
    bool opened_ = false;
    bool animated_ = false;
    int shown_ = 0; // frames since the beginning of the file
    int played_ = 0;
    QSize size_;
    std::unique_ptr<QImageReader> reader_;
    std::optional<AnimatedPng> png_;
    std::size_t at_ = 0;
    QImage canvas_;
};

FilePicture::FilePicture(QObject* parent) : Picture(parent) {
    timer_.setSingleShot(true);
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_, &QTimer::timeout, this, [this] {
        waited_ = true;
        step();
    });
}

FilePicture::~FilePicture() = default;

void FilePicture::open(const QString& file) {
    reader_ = std::make_shared<Reader>(file);
    next_.reset();
    timer_.stop();
    delay_ms_ = -1;
    waited_ = true;
    read();
}

void FilePicture::read() {
    worker_.run([self = QPointer(this), reader = reader_] {
        std::optional<Frame> frame = reader->next();
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, reader, frame] {
            if (self != nullptr && reader == self->reader_ && frame) {
                self->arrived(*frame);
            }
        });
    });
}

void FilePicture::arrived(const Frame& frame) {
    if (!frame.error.isEmpty() || frame.image.isNull()) {
        Q_EMIT failed(frame.error);
        return;
    }
    next_ = frame;
    step();
}

// Shows the next frame if it is ready and its time has come.
void FilePicture::step() {
    if (!next_ || !waited_ || ((paused_ || !shown_) && isReady())) {
        return;
    }
    const Frame frame = std::move(*next_);
    next_.reset();
    waited_ = false;
    format_ = frame.format;
    setImage(frame.image, reader_->size());
    if (frame.delay_ms >= 0) {
        timer_.start(frame.delay_ms);
        read();
    }
}

void FilePicture::setShown(bool shown) {
    if (std::exchange(shown_, shown) != shown && shown) {
        step();
    }
}

void FilePicture::pauseOrPlay() {
    paused_ = !paused_;
    step();
}

// ---------------------------------------------------------------- view

PictureView::PictureView(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    setAcceptedMouseButtons(Qt::LeftButton);
    setActiveFocusOnTab(true);
    connect(this, &PictureView::lookChanged, this, &PictureView::hasMoved);
    // After the end of a zoom
    detail_timer_.setSingleShot(true);
    detail_timer_.setInterval(80);
    connect(&detail_timer_, &QTimer::timeout, this, [this] {
        if (picture_ == nullptr || window() == nullptr) {
            return;
        }
        const QRectF all = area();
        const double by = scale();
        const QRectF part =
            QRectF(-all.topLeft() / by, size() / by).intersected({QPointF(), picture_->size()});
        picture_->want(part, by * window()->effectiveDevicePixelRatio());
    });
}

PictureView::~PictureView() {
    if (picture_ != nullptr) {
        picture_->setShown(false);
    }
}

void PictureView::setPicture(Picture* picture) {
    if (picture == picture_) {
        return;
    }
    if (picture_ != nullptr) {
        picture_->disconnect(this);
        picture_->setShown(false);
    }
    picture_ = picture;
    if (picture != nullptr) {
        connect(picture, &Picture::changed, this, &PictureView::hasMoved);
        connect(picture, &Picture::detailChanged, this, &QQuickItem::update);
        connect(picture, &Picture::zoomWanted, this, [this](double factor) {
            factor == 0 ? fit() : zoomAt(QPointF(width() / 2, height() / 2), factor);
        });
        picture->setShown(isVisible());
    }
    Q_EMIT pictureChanged();
    hasMoved();
}

void PictureView::itemChange(ItemChange change, const ItemChangeData& data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemVisibleHasChanged && picture_ != nullptr) {
        picture_->setShown(data.boolValue);
    } else if (change == ItemDevicePixelRatioHasChanged) {
        hasMoved();
    }
}

void PictureView::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size()) {
        hasMoved();
    }
}

double PictureView::actual() const {
    const bool pixels = picture_ != nullptr && !picture_->isDrawing() && window() != nullptr;
    return pixels ? 1 / window()->effectiveDevicePixelRatio() : 1;
}

double PictureView::fitting() const {
    if (picture_ == nullptr || picture_->size().isEmpty()) {
        return 1;
    }
    const QSizeF size = picture_->size();
    return std::max(1e-6, std::min({actual(), (width() - (2 * inset_)) / size.width(),
                                    (height() - (2 * inset_)) / size.height()}));
}

double PictureView::scale() const {
    return picture_ != nullptr && picture_->zoom ? *picture_->zoom * actual() : fitting();
}

QRectF PictureView::area() const {
    if (picture_ == nullptr) {
        return {};
    }
    const double by = scale();
    const QPointF middle(width() / 2, height() / 2);
    return {middle - (picture_->center * by), picture_->size() * by};
}

// A picture that is smaller than the view is in the middle. A larger one has no empty edge.
void PictureView::clamp() {
    const double by = scale();
    const auto inside = [by](double center, double size, double view) {
        const double half = view / 2 / by;
        return size <= 2 * half ? size / 2 : std::clamp(center, half, size - half);
    };
    const QSizeF size = picture_->size();
    picture_->center = {inside(picture_->center.x(), size.width(), width()),
                        inside(picture_->center.y(), size.height(), height())};
}

void PictureView::hasMoved() {
    if (picture_ != nullptr && width() > 0 && height() > 0) {
        clamp();
        const QRectF all = area();
        const bool larger = all.width() > width() + 1 || all.height() > height() + 1;
        setCursor(!larger ? Qt::ArrowCursor : drag_ ? Qt::ClosedHandCursor : Qt::OpenHandCursor);
        if (picture_->isDrawing()) {
            detail_timer_.start();
        }
    }
    update();
    Q_EMIT moved();
}

void PictureView::zoomAt(QPointF point, double factor) {
    if (picture_ == nullptr || !picture_->isReady()) {
        return;
    }
    const double before = scale();
    const double least = std::min(fitting(), actual() / 10);
    const double now = std::clamp(before * factor, least, actual() * largest_zoom);
    const QPointF from_middle = point - QPointF(width() / 2, height() / 2);
    picture_->center += from_middle * ((1 / before) - (1 / now));
    picture_->zoom = now / actual();
    hasMoved();
}

void PictureView::fit() {
    if (picture_ != nullptr) {
        picture_->zoom.reset();
        hasMoved();
    }
}

void PictureView::moveBy(QPointF distance) {
    if (picture_ != nullptr) {
        picture_->center -= distance / scale();
        hasMoved();
    }
}

QString PictureView::zoomText() const {
    if (picture_ == nullptr || !picture_->isReady()) {
        return {};
    }
    return tr("%1 %").arg(QLocale().toString(qRound(scale() / actual() * 100)));
}

// ---------------------------------------------------------------- looks

namespace {

// An image as textures that each graphics card can hold
class ImageNode : public QSGNode {
public:
    void setImage(QQuickWindow* window, const QImage& image, bool still) {
        if (image.cacheKey() == key_) {
            return;
        }
        key_ = image.cacheKey();
        size_ = image.size();
        scene::remove_children(this);
        tiles_.clear();
        for (int y = 0; y < image.height(); y += tile_size) {
            for (int x = 0; x < image.width(); x += tile_size) {
                const QRect part = QRect(x, y, tile_size, tile_size).intersected(image.rect());
                // One pixel more on each side, so that no line shows between two tiles
                const QRect with_edge = part.adjusted(-1, -1, 1, 1).intersected(image.rect());
                const QImage content = with_edge == image.rect() ? image : image.copy(with_edge);
                QSGTexture* texture = window->createTextureFromImage(
                    content,
                    still ? QQuickWindow::TextureHasMipmaps : QQuickWindow::CreateTextureOptions());
                QSGImageNode* node = window->createImageNode();
                node->setTexture(texture);
                node->setOwnsTexture(true);
                node->setSourceRect(part.translated(-with_edge.topLeft()));
                node->setMipmapFiltering(still ? QSGTexture::Linear : QSGTexture::None);
                appendChildNode(node);
                tiles_.emplace_back(node, part);
            }
        }
    }
    void place(const QRectF& area, bool sharp) {
        const double x = area.width() / size_.width();
        const double y = area.height() / size_.height();
        for (const auto& [node, part] : tiles_) {
            node->setRect(QRectF(area.x() + (part.x() * x), area.y() + (part.y() * y),
                                 part.width() * x, part.height() * y));
            node->setFiltering(sharp ? QSGTexture::Nearest : QSGTexture::Linear);
        }
    }
    bool isEmpty() const { return tiles_.empty(); }

private:
    qint64 key_ = 0;
    QSize size_;
    std::vector<std::pair<QSGImageNode*, QRect>> tiles_;
};

class CheckerNode : public QSGGeometryNode {
public:
    CheckerNode() {
        setGeometry(&geometry_);
        setMaterial(&material_);
        material_.setHorizontalWrapMode(QSGTexture::Repeat);
        material_.setVerticalWrapMode(QSGTexture::Repeat);
        material_.setFiltering(QSGTexture::Nearest);
    }
    void setColors(QQuickWindow* window, const QColor& light, const QColor& dark) {
        if (texture_ != nullptr && light == light_ && dark == dark_) {
            return;
        }
        light_ = light;
        dark_ = dark;
        QImage image(2, 2, QImage::Format_ARGB32_Premultiplied);
        image.fill(light);
        image.setPixelColor(1, 0, dark);
        image.setPixelColor(0, 1, dark);
        texture_.reset(window->createTextureFromImage(image));
        material_.setTexture(texture_.get());
        markDirty(DirtyMaterial);
    }
    void place(const QRectF& area) {
        QSGGeometry::updateTexturedRectGeometry(
            &geometry_, area, {0, 0, area.width() / (2 * checker), area.height() / (2 * checker)});
        markDirty(DirtyGeometry);
    }

private:
    QSGGeometry geometry_{QSGGeometry::defaultAttributes_TexturedPoint2D(), 4};
    QSGTextureMaterial material_;
    std::unique_ptr<QSGTexture> texture_;
    QColor light_;
    QColor dark_;
};

class ViewNode : public QSGNode {
public:
    ViewNode() {
        for (QSGNode* node :
             {&back, static_cast<QSGNode*>(&image), static_cast<QSGNode*>(&detail)}) {
            node->setFlag(OwnedByParent, false);
            appendChildNode(node);
        }
        checkers.setFlag(OwnedByParent, false);
    }
    QSGNode back;
    CheckerNode checkers;
    ImageNode image;
    ImageNode detail;
};

} // namespace

QSGNode* PictureView::updatePaintNode(QSGNode* old, UpdatePaintNodeData* /*data*/) {
    if (picture_ == nullptr || !picture_->isReady() || width() <= 0) {
        delete old;
        return nullptr;
    }
    auto* root = static_cast<ViewNode*>(old);
    if (root == nullptr) {
        root = new ViewNode;
    }
    const double ratio = window()->effectiveDevicePixelRatio();
    QRectF all = area();
    // On whole pixels, so that a picture at its actual size is sharp
    all.moveTo(std::round(all.x() * ratio) / ratio, std::round(all.y() * ratio) / ratio);
    const bool sharp = !picture_->isDrawing() && scale() * ratio >= sharp_pixels_from;
    const bool still = !picture_->image().isNull();
    root->image.setImage(window(), picture_->image(), still);
    root->image.place(all, sharp);
    const Picture::Detail& detail = picture_->detail();
    if (detail.image.isNull()) {
        scene::remove_children(&root->detail);
        root->detail.setImage(window(), {}, false);
    } else {
        root->detail.setImage(window(), detail.image, false);
        const double by = scale();
        root->detail.place({all.topLeft() + (detail.part.topLeft() * by), detail.part.size() * by},
                           false);
    }
    const bool transparent = picture_->image().hasAlphaChannel();
    if (transparent != (root->checkers.parent() != nullptr)) {
        transparent ? root->back.appendChildNode(&root->checkers)
                    : root->back.removeChildNode(&root->checkers);
    }
    if (transparent) {
        root->checkers.setColors(window(), light_, dark_);
        root->checkers.place(all);
    }
    return root;
}

// ---------------------------------------------------------------- input

void PictureView::keyPressEvent(QKeyEvent* event) {
    const QPointF middle(width() / 2, height() / 2);
    switch (event->key()) {
    case Qt::Key_Left:
        moveBy({key_step, 0});
        break;
    case Qt::Key_Right:
        moveBy({-key_step, 0});
        break;
    case Qt::Key_Up:
        moveBy({0, key_step});
        break;
    case Qt::Key_Down:
        moveBy({0, -key_step});
        break;
    case Qt::Key_Plus:
    case Qt::Key_Equal:
        zoomAt(middle, wheel_zoom);
        break;
    case Qt::Key_Minus:
        zoomAt(middle, 1 / wheel_zoom);
        break;
    case Qt::Key_0:
        fit();
        break;
    case Qt::Key_Space:
        if (picture_ != nullptr) {
            picture_->pauseOrPlay();
        }
        break;
    default:
        event->ignore();
    }
}

void PictureView::mousePressEvent(QMouseEvent* event) {
    forceActiveFocus(Qt::MouseFocusReason);
    drag_ = event->position();
    setKeepMouseGrab(true);
    hasMoved();
}

void PictureView::mouseMoveEvent(QMouseEvent* event) {
    if (drag_) {
        const QPointF from = *drag_;
        drag_ = event->position();
        moveBy(*drag_ - from);
    }
}

void PictureView::mouseReleaseEvent(QMouseEvent* /*event*/) {
    drag_.reset();
    setKeepMouseGrab(false);
    hasMoved();
}

// Fits, or goes to the actual size if it fits already.
void PictureView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (picture_ == nullptr) {
        return;
    }
    if (picture_->zoom) {
        fit();
    } else if (fitting() < actual()) {
        zoomAt(event->position(), actual() / fitting());
    }
}

void PictureView::wheelEvent(QWheelEvent* event) {
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        const double steps = event->pixelDelta().isNull() ? event->angleDelta().y() / 120.0
                                                          : event->pixelDelta().y() / 50.0;
        zoomAt(event->position(), std::pow(wheel_zoom, steps));
        return;
    }
    moveBy(event->pixelDelta().isNull() ? QPointF(event->angleDelta()) / 2
                                        : QPointF(event->pixelDelta()));
}

} // namespace ord
