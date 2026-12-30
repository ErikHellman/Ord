// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "drawing_preview.h"

#include "picture_viewer.h"

#include <QBuffer>
#include <QClipboard>
#include <QGuiApplication>
#include <QImageReader>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>
#include <cmath>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

constexpr double first_scale = 2;         // of the image for all sizes
constexpr double most_pixels = 6'000'000; // of it, and of a detail
constexpr double largest_side = 1'000'000;

// The plugin of Qt draws, so the library loads only for a drawing. It has no scripts.
QImage draw_part(const QByteArray& svg, const QSizeF& size, const QRectF& part, double scale) {
    QBuffer buffer;
    buffer.setData(svg);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "svg");
    reader.setAutoDetectImageFormat(false);
    const QSize whole = (size * scale).toSize().expandedTo({1, 1});
    reader.setScaledSize(whole);
    if (part != QRectF({}, size)) {
        reader.setScaledClipRect(QRectF(part.topLeft() * scale, part.size() * scale).toRect());
    }
    QImage image = reader.read();
    if (!image.isNull()) {
        image.convertTo(QImage::Format_RGBA8888_Premultiplied);
    }
    return image;
}

} // namespace

// Qt would load pictures from other files that the drawing names. So only those inside of it stay.
// The text is read as XML, because entities can hide a name.
QByteArray Drawing::withoutLinks(const QByteArray& svg, QString* error) {
    QXmlStreamReader in(svg);
    QByteArray result;
    result.reserve(svg.size());
    QXmlStreamWriter out(&result);
    int hidden = 0; // depth inside of an element that is left out
    while (!in.atEnd()) {
        switch (in.readNext()) {
        case QXmlStreamReader::StartElement: {
            if (hidden > 0 || in.name() == "script"_L1 || in.name() == "foreignObject"_L1) {
                ++hidden;
                break;
            }
            out.writeStartElement(in.qualifiedName().toString());
            for (const QXmlStreamNamespaceDeclaration& space : in.namespaceDeclarations()) {
                out.writeAttribute(space.prefix().isEmpty() ? u"xmlns"_s
                                                            : u"xmlns:"_s + space.prefix(),
                                   space.namespaceUri().toString());
            }
            for (const QXmlStreamAttribute& attribute : in.attributes()) {
                const QStringView value = attribute.value().trimmed();
                const bool link = attribute.name() == "href"_L1 || attribute.name() == "base"_L1;
                if (!link || value.startsWith(u'#') || value.startsWith("data:"_L1)) {
                    out.writeAttribute(attribute.qualifiedName().toString(),
                                       attribute.value().toString());
                }
            }
            break;
        }
        case QXmlStreamReader::EndElement:
            hidden > 0 ? static_cast<void>(--hidden) : out.writeEndElement();
            break;
        case QXmlStreamReader::Characters:
            if (hidden == 0) {
                out.writeCharacters(in.text().toString());
            }
            break;
        default:
            break;
        }
    }
    if (in.hasError() && error != nullptr) {
        *error = tr("Line %1: %2").arg(in.lineNumber()).arg(in.errorString());
    }
    return in.hasError() ? QByteArray() : result;
}

Drawing::Result Drawing::draw(const QByteArray& text) {
    Result result;
    const QByteArray svg = withoutLinks(text, &result.error);
    if (svg.isEmpty()) {
        return result;
    }
    result = {.svg = svg, .size = {}, .image = {}, .error = {}};
    QBuffer buffer;
    buffer.setData(svg);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "svg");
    reader.setAutoDetectImageFormat(false);
    const QSizeF size = reader.size();
    if (size.isEmpty() || size.width() > largest_side || size.height() > largest_side) {
        result.error = tr("This is no SVG picture with a size");
        return result;
    }
    const double pixels = size.width() * size.height();
    const double scale = std::min(first_scale, std::sqrt(most_pixels / pixels));
    result.size = size;
    result.image = draw_part(svg, size, {{}, size}, scale);
    if (result.image.isNull()) {
        result.error = reader.errorString();
    }
    return result;
}

void Drawing::show(const Result& result) {
    ++wanted_;
    svg_ = result.svg;
    setImage(result.image, result.size);
}

void Drawing::want(const QRectF& part, double scale) {
    ++wanted_;
    if (!isReady() || part.isEmpty()) {
        return;
    }
    const double now = image().width() / size().width();
    if (scale <= now) {
        if (!detail().image.isNull()) {
            setDetail({});
        }
        return;
    }
    scale = std::min(scale, std::sqrt(most_pixels / (part.width() * part.height())));
    // On whole pixels of the detail, so that it does not move against the rest
    const QRectF on_pixels(
        std::floor(part.x() * scale) / scale, std::floor(part.y() * scale) / scale,
        std::ceil(part.width() * scale) / scale, std::ceil(part.height() * scale) / scale);
    worker_.run([self = QPointer(this), wanted = wanted_, svg = svg_, size = size(), on_pixels,
                 scale] {
        const QImage image = draw_part(svg, size, on_pixels, scale);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, wanted, image, on_pixels] {
            if (self != nullptr && self->wanted_ == wanted) {
                self->setDetail({.image = image, .part = on_pixels});
            }
        });
    });
}

void DrawingPreview::render(const Text& text) {
    inBackground(
        [text](const std::function<bool()>&) {
            return Drawing::draw(QByteArray::fromStdString(text.str()));
        },
        [this](const Drawing::Result& result) {
            if (result.error.isEmpty()) { // the last picture stays while the text is not complete
                drawing_.show(result);
            }
            if (result.error != error_) {
                error_ = result.error;
                Q_EMIT errorChanged();
            }
        });
}

bool DrawingPreview::run(CommandId command) {
    return run_picture_command(drawing_, command) || Preview::run(command);
}

} // namespace ord
