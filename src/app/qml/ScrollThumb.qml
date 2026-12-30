// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// Shows where a list is, if not all of it is visible.
Rectangle {
    required property Flickable list
    readonly property real part: list.contentHeight > 0 ? list.height / list.contentHeight : 1

    anchors { right: parent.right; rightMargin: 3 }
    y: list.y + (list.contentY - list.originY) * part
    width: 4
    height: Math.max(20, list.height * part)
    radius: 2
    color: Theme.fgMuted
    opacity: 0.4
    visible: list.visible && part < 1
}
