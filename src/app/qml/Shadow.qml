// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Effects

// In a file of its own, so that QtQuick.Effects loads only where windows float.
RectangularShadow {
    radius: 14
    blur: 28
    offset.y: 6
    color: "#59000000"
}
