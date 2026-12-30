// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "pdf_text_look.h"

#include <QAbstractTextDocumentLayout>
#include <QGlyphRun>
#include <QPainterPath>
#include <QRawFont>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QTextOption>

#include <algorithm>
#include <cmath>
#include <format>
#include <map>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

void add_number(std::string& to, double value) {
    const std::string digits = std::format("{:.3f}", value);
    const std::size_t end = digits.find_last_not_of('0');
    to.append(digits, 0, digits[end] == '.' ? end : end + 1);
    to += ' ';
}

// The operators of PDF for a path. y goes down, as everywhere in a look.
void add_path(std::string& to, const QPainterPath& path, QPointF origin) {
    const auto point = [&](const QPainterPath::Element& each) {
        add_number(to, box_padding + ((origin.x() + each.x) / box_units));
        add_number(to, box_padding + ((origin.y() + each.y) / box_units));
    };
    for (int i = 0; i < path.elementCount(); ++i) {
        const QPainterPath::Element each = path.elementAt(i);
        if (each.isMoveTo()) {
            point(each);
            to += "m\n";
        } else if (each.isLineTo()) {
            point(each);
            to += "l\n";
        } else if (i + 2 < path.elementCount()) {
            point(each);
            point(path.elementAt(i + 1));
            point(path.elementAt(i + 2));
            to += "c\n";
            i += 2;
        }
    }
}

} // namespace

QFont box_font(float size) {
    QFont font(QStringList{u"Helvetica"_s, u"Arial"_s, u"sans-serif"_s});
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(double{size} * box_units))));
    font.setHintingPreference(QFont::PreferNoHinting);
    return font;
}

BoxLook lay_out_box(const QString& text, float size, float width) {
    QTextDocument document;
    document.setDocumentMargin(0);
    document.setUndoRedoEnabled(false);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    option.setUseDesignMetrics(true);
    document.setDefaultTextOption(option);
    document.setDefaultFont(box_font(size));
    document.setTextWidth(std::max(1.0, double{width - (2 * box_padding)} * box_units));
    document.setPlainText(text);

    BoxLook result;
    result.height =
        static_cast<float>((document.size().height() / box_units) + (2 * double{box_padding}));
    result.look = {.text = text.toStdString(), .size = size, .shapes = {}};
    std::string& shapes = result.look.shapes;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        const QPointF origin = document.documentLayout()->blockBoundingRect(block).topLeft();
        // Without its length, the layout of a block gives nothing.
        for (const QGlyphRun& run : block.layout()->glyphRuns(0, block.length())) {
            const QRawFont font = run.rawFont();
            const QList<quint32> glyphs = run.glyphIndexes();
            const QList<QPointF> places = run.positions();
            std::map<quint32, QPainterPath> paths;
            for (qsizetype i = 0; i < std::min(glyphs.size(), places.size()); ++i) {
                const auto [found, is_new] = paths.try_emplace(glyphs[i]);
                if (is_new) {
                    found->second = font.pathForGlyph(glyphs[i]);
                }
                if (!found->second.isEmpty()) {
                    add_path(shapes, found->second, origin + places[i]);
                    shapes += "f\n";
                }
            }
        }
    }
    return result;
}

} // namespace ord
