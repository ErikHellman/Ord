// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "font_viewer.h"

#include "facts.h"

#include <QClipboard>
#include <QFile>
#include <QGuiApplication>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QSGImageNode>

#include <algorithm>
#include <utility>

namespace ord {

namespace {

constexpr qint64 most_bytes = qint64{256} * 1024 * 1024;

struct Loaded {
    std::shared_ptr<const Font> font;
    QStringList names;
    int number = 0;
};

Loaded load(const std::filesystem::path& name, std::optional<int> number) {
    QFile file(name);
    if (!file.open(QIODevice::ReadOnly) || file.size() > most_bytes) {
        return {};
    }
    std::string bytes = file.readAll().toStdString();
    Loaded result;
    const int count = Font::count(bytes);
    for (int i = 0; count > 1 && i < count; ++i) {
        result.names += QString::fromStdString(Font::name_of(bytes, i));
    }
    const auto usual = std::ranges::find_if(
        result.names, [](const QString& each) { return each.endsWith(u" Regular"); });
    result.number = number                        ? std::clamp(*number, 0, std::max(count - 1, 0))
                    : usual != result.names.end() ? static_cast<int>(usual - result.names.begin())
                                                  : 0;
    result.font = Font::open(std::move(bytes), result.number);
    return result;
}

void draw_glyph(QPainter& painter, const Font& font, std::uint32_t glyph, QPointF at, double size,
                const QColor& color) {
    if (const auto steps = font.outline(glyph); !steps.empty()) {
        const auto point = [&](float x, float y) {
            return QPointF(at.x() + (double{x} * size), at.y() + (double{y} * size));
        };
        QPainterPath path;
        path.setFillRule(Qt::WindingFill);
        for (const Font::Step& step : steps) {
            switch (step.kind) {
            case Font::Step::Kind::Move:
                path.closeSubpath();
                path.moveTo(point(step.x, step.y));
                break;
            case Font::Step::Kind::Line:
                path.lineTo(point(step.x, step.y));
                break;
            case Font::Step::Kind::Quadratic:
                path.quadTo(point(step.x1, step.y1), point(step.x, step.y));
                break;
            case Font::Step::Kind::Cubic:
                path.cubicTo(point(step.x1, step.y1), point(step.x2, step.y2),
                             point(step.x, step.y));
                break;
            }
        }
        path.closeSubpath();
        painter.fillPath(path, color);
        return;
    }
    if (const Font::Picture picture = font.picture(glyph); picture.width > 0) {
        const QImage image(picture.pixels.data(), picture.width, picture.height,
                           picture.width * qsizetype{4}, QImage::Format_ARGB32_Premultiplied);
        const double scale = double{picture.scale} * size;
        painter.drawImage(QRectF(at.x() + (double{picture.left} * size),
                                 at.y() + (double{picture.top} * size), picture.width * scale,
                                 picture.height * scale),
                          image);
    }
}

} // namespace

// ---------------------------------------------------------------- viewer

FontViewer::FontViewer(std::filesystem::path file, QObject* parent)
    : Viewer(parent), file_(std::move(file)) {
    open({});
}

void FontViewer::open(std::optional<int> number) {
    stamp_ = stamp_of(file_);
    background_.run(
        this,
        [file = file_, number](const std::stop_token& /*stop*/) { return load(file, number); },
        [this](Loaded loaded) {
            if (loaded.font == nullptr) {
                Q_EMIT failed({});
                return;
            }
            shown_ = std::move(loaded.font);
            names_ = std::move(loaded.names);
            number_ = loaded.number;
            Facts facts;
            const auto text = [](const std::string& value) {
                return QString::fromStdString(value);
            };
            facts.add(tr("Version"), text(shown_->version));
            facts.add(tr("Designer"), text(shown_->designer));
            facts.add(tr("Copyright"), text(shown_->copyright));
            facts.add(tr("License"), text(shown_->license));
            facts.add(tr("License link"), text(shown_->license_link));
            facts_ = facts.take();
            selected_ = -1;
            Q_EMIT changed();
            Q_EMIT selectedChanged();
        });
}

void FontViewer::checkDisk() {
    const FileStamp now = stamp_of(file_);
    if (now != FileStamp{} && now != stamp_) {
        open(number_);
    }
}

void FontViewer::setFont(int number) {
    if (number != number_ && number >= 0 && number < names_.size()) {
        open(number);
    }
}

bool FontViewer::run(CommandId command) {
    if (command == CommandId::Copy) {
        if (selected_ >= 0) {
            QGuiApplication::clipboard()->setText(characterAt(selected_));
        }
        return true;
    }
    return Viewer::run(command);
}

QString FontViewer::title() const {
    return shown_ != nullptr ? QString::fromStdString(shown_->family) : QString();
}

QString FontViewer::subtitle() const {
    if (shown_ == nullptr) {
        return {};
    }
    const QString count = tr("%1 characters").arg(QLocale().toString(characters()));
    return shown_->style.empty() ? count : QString::fromStdString(shown_->style) + u" · " + count;
}

int FontViewer::characters() const {
    return shown_ != nullptr ? static_cast<int>(shown_->characters.size()) : 0;
}

QString FontViewer::sample() const {
    return shown_ != nullptr ? QString::fromStdString(shown_->sample) : QString();
}

QString FontViewer::characterAt(int place) const {
    if (place < 0 || place >= characters()) {
        return {};
    }
    const char32_t character = shown_->characters[static_cast<std::size_t>(place)];
    return QString::fromUcs4(&character, 1);
}

void FontViewer::setSelected(int place) {
    place = std::clamp(place, -1, characters() - 1);
    if (place != selected_) {
        selected_ = place;
        Q_EMIT selectedChanged();
    }
}

QString FontViewer::selectedCode() const {
    return selected_ < 0 ? QString()
                         : QStringLiteral("U+%1")
                               .arg(static_cast<uint>(
                                        shown_->characters[static_cast<std::size_t>(selected_)]),
                                    4, 16, QLatin1Char('0'))
                               .toUpper();
}

QString FontViewer::selectedName() const {
    return selected_ < 0 ? QString()
                         : QString::fromStdString(character_name(
                               shown_->characters[static_cast<std::size_t>(selected_)]));
}

// ---------------------------------------------------------------- text

FontText::FontText(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    connect(this, &FontText::changed, this, &FontText::redraw);
}

void FontText::setViewer(FontViewer* viewer) {
    if (viewer == viewer_) {
        return;
    }
    if (viewer_ != nullptr) {
        disconnect(viewer_, nullptr, this, nullptr);
    }
    viewer_ = viewer;
    if (viewer != nullptr) {
        connect(viewer, &FontViewer::changed, this, &FontText::redraw);
    }
    Q_EMIT changed();
}

void FontText::redraw() {
    stale_ = true;
    update();
}

void FontText::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size()) {
        redraw();
    }
}

void FontText::itemChange(ItemChange change, const ItemChangeData& data) {
    if (change == ItemDevicePixelRatioHasChanged) {
        redraw();
    }
    QQuickItem::itemChange(change, data);
}

QSGNode* FontText::updatePaintNode(QSGNode* old, UpdatePaintNodeData* /*data*/) {
    auto* node = static_cast<QSGImageNode*>(old);
    if (width() <= 0 || height() <= 0 || viewer_ == nullptr || !viewer_->isReady()) {
        delete node;
        return nullptr;
    }
    if (node != nullptr && !std::exchange(stale_, false)) {
        return node;
    }
    stale_ = false;
    const Font& font = *viewer_->shown();
    const double ratio = window()->effectiveDevicePixelRatio();
    QImage image((size() * ratio).toSize(), QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(ratio);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    // The line of the font is in the middle.
    const double baseline =
        (height() + (static_cast<double>(font.ascent - font.descent) * size_)) / 2;
    const auto draw = [&](const Font::Line& line, double x) {
        for (const Font::Glyph& glyph : line.glyphs) {
            const QPointF at(x + (double{glyph.x} * size_), baseline + (double{glyph.y} * size_));
            if (at.x() > width()) {
                break;
            }
            draw_glyph(painter, font, glyph.number, at, size_, color_);
        }
    };
    if (cells_ <= 0) {
        draw(font.lay_out(text_.toStdString()), 0);
    } else {
        const double cell = width() / cells_;
        for (int i = 0; i < cells_ && first_ + i < viewer_->characters(); ++i) {
            const Font::Line line = font.lay_out(viewer_->characterAt(first_ + i).toStdString());
            painter.save();
            painter.setClipRect(QRectF(i * cell, 0, cell, height()));
            draw(line, ((i + 0.5) * cell) - (double{line.width} * size_ / 2));
            painter.restore();
        }
    }
    painter.end();

    if (node == nullptr) {
        node = window()->createImageNode();
        node->setOwnsTexture(true);
    }
    node->setTexture(window()->createTextureFromImage(image, QQuickWindow::TextureHasAlphaChannel));
    node->setRect(boundingRect());
    return node;
}

} // namespace ord
