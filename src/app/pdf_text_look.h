// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/pdf_annotations.h"

#include <QFont>
#include <QString>

namespace ord {

// A text box is laid out in units of a tenth of a point. The field in which the user types has the
// same units and the same font, so its lines break at the same words.
inline constexpr double box_units = 10;
inline constexpr float box_padding = 3;

QFont box_font(float size);

struct BoxLook {
    PdfAnnotations::TextLook look;
    float height = 0; // of the whole box, in points
};
// `width` is that of the whole box, in points.
BoxLook lay_out_box(const QString& text, float size, float width);

} // namespace ord
