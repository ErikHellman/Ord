// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// A round button with an icon.
Item {
    id: button

    property string icon
    property string label
    property color ink: Theme.fgMuted
    signal clicked

    width: 28
    height: 28

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: Theme.surface3
        opacity: tap.pressed ? 1 : hover.hovered ? 0.7 : 0
        scale: tap.pressed ? 0.96 : 1
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        Behavior on scale { NumberAnimation { duration: Theme.quick } }
    }
    Icon {
        anchors.centerIn: parent
        name: button.icon
        color: button.ink
    }
    HoverHandler { id: hover }
    TapHandler {
        id: tap
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: button.clicked()
    }
    Accessible.role: Accessible.Button
    Accessible.name: label
    Accessible.onPressAction: clicked()
}
