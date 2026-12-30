// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/diagram/diagram.h"
#include "page_layout.h"

#include <QImage>
#include <QRectF>

namespace ord {

// The size of texts in a diagram
MeasureText diagram_measure(const PageLook& look);

// Paints the part of a diagram that is in `area`, which begins at `from` of the diagram. One
// unit of the diagram has `scale` pixels.
QImage diagram_image(const Diagram& diagram, const PageLook& look, QSizeF area, QPointF from,
                     double scale, double ratio);

} // namespace ord
