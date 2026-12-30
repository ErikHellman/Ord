// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "diagram_picture.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPolygonF>

#include <array>

namespace ord {
namespace {

constexpr double text_size = 14;

QFont font_of(const PageLook& look, bool bold) {
    QFont font(look.font);
    font.setPixelSize(static_cast<int>(text_size));
    font.setWeight(bold ? QFont::Bold : QFont::Normal);
    font.setHintingPreference(QFont::PreferNoHinting); // the same at each zoom
    return font;
}

QColor color_of(DiagramColor color, std::uint8_t slice, const PageLook& look) {
    const auto syntax = [&look](SyntaxKind kind) {
        return look.syntax.at(static_cast<std::size_t>(kind));
    };
    switch (color) {
    case DiagramColor::None:
        return Qt::transparent;
    case DiagramColor::Paper:
        return look.paper;
    case DiagramColor::Node:
        return look.code_back;
    case DiagramColor::Group: {
        QColor soft = look.code_back;
        soft.setAlphaF(0.45F);
        return soft;
    }
    case DiagramColor::Note:
        return look.soft;
    case DiagramColor::Edge:
        return look.muted;
    case DiagramColor::Border: {
        QColor border = look.muted;
        border.setAlphaF(0.45F);
        return border;
    }
    case DiagramColor::Text:
        return look.text;
    case DiagramColor::Muted:
        return look.muted;
    case DiagramColor::Accent:
        return look.accent;
    case DiagramColor::Danger:
        return look.danger;
    case DiagramColor::Slice: {
        const std::array colors{look.accent,
                                syntax(SyntaxKind::Function),
                                syntax(SyntaxKind::String),
                                syntax(SyntaxKind::Keyword),
                                syntax(SyntaxKind::Type),
                                look.danger,
                                look.muted};
        const QColor base = colors.at(slice % colors.size());
        return slice < colors.size() ? base : base.darker(100 + (slice / 7 * 20));
    }
    }
    return Qt::transparent;
}

} // namespace

MeasureText diagram_measure(const PageLook& look) {
    return [normal = QFontMetricsF(font_of(look, false)),
            strong = QFontMetricsF(font_of(look, true))](std::string_view line, bool bold) {
        const QFontMetricsF& metrics = bold ? strong : normal;
        return DiagramSize{.width = metrics.horizontalAdvance(
                               QString::fromUtf8(line.data(), static_cast<qsizetype>(line.size()))),
                           .height = metrics.height()};
    };
}

QImage diagram_image(const Diagram& diagram, const PageLook& look, QSizeF area, QPointF from,
                     double scale, double ratio) {
    QImage image((area * ratio).toSize().expandedTo({1, 1}), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    painter.scale(scale * ratio, scale * ratio);
    painter.translate(-from);
    const QRectF shown(from, area / scale);
    std::size_t next = 0;
    const auto labels_until = [&](std::size_t shapes) {
        for (; next < diagram.labels.size() && diagram.labels[next].after <= shapes; ++next) {
            const Diagram::Label& label = diagram.labels[next];
            painter.setFont(font_of(look, label.bold));
            painter.setPen(color_of(label.color, 0, look));
            const QFontMetricsF metrics(painter.font());
            const QString text = QString::fromStdString(label.text);
            const double width = metrics.horizontalAdvance(text);
            const double x = label.align == Diagram::Align::Left     ? label.at.x
                             : label.align == Diagram::Align::Center ? label.at.x - (width / 2)
                                                                     : label.at.x - width;
            const double y = label.at.y - (metrics.height() / 2);
            if (shown.intersects(QRectF(x, y, width + 1, metrics.height()))) {
                painter.drawText(QPointF(x, y + metrics.ascent()), text);
            }
        }
    };
    for (std::size_t i = 0; i < diagram.shapes.size(); ++i) {
        labels_until(i);
        const Diagram::Shape& shape = diagram.shapes[i];
        QPolygonF points;
        points.reserve(static_cast<qsizetype>(shape.points.size()));
        for (const DiagramPoint point : shape.points) {
            points.append(QPointF(point.x, point.y));
        }
        if (!points.boundingRect().adjusted(-4, -4, 4, 4).intersects(shown)) {
            continue;
        }
        QPen pen(Qt::NoPen);
        if (shape.stroke != DiagramColor::None) {
            pen = QPen(color_of(shape.stroke, 0, look), shape.width, Qt::SolidLine, Qt::RoundCap,
                       Qt::RoundJoin);
            if (shape.dashed) {
                pen.setCapStyle(Qt::FlatCap);
                pen.setDashPattern({4, 3});
            }
        }
        painter.setPen(pen);
        painter.setBrush(color_of(shape.fill, shape.slice, look));
        if (!shape.closed) {
            painter.drawPolyline(points);
        } else {
            painter.drawPolygon(points);
        }
    }
    labels_until(diagram.shapes.size());
    painter.end();
    image.setDevicePixelRatio(ratio);
    return image;
}

} // namespace ord
