// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// A button with an icon or a few characters. One that is on is an amber pill.
Item {
    id: button

    property string icon
    property string glyph
    property string label
    property bool on: false
    property color ink: on ? Theme.accentInk : Theme.fgMuted
    property real radius: height / 2
    signal clicked

    width: 28
    height: 28

    Rectangle {
        anchors.fill: parent
        radius: button.radius
        color: button.on ? Theme.accentSoft : Theme.surface3
        border { width: button.on ? 1 : 0; color: Theme.accent }
        opacity: button.on || tap.pressed ? 1 : hover.hovered ? 0.7 : 0
        scale: tap.pressed ? 0.96 : 1
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        Behavior on scale { NumberAnimation { duration: Theme.quickMove } }
    }
    Icon {
        anchors.centerIn: parent
        visible: button.icon !== ""
        name: button.icon
        color: button.ink
    }
    Text {
        anchors.centerIn: parent
        text: button.glyph
        color: button.ink
        font { family: Theme.font; pixelSize: 13; weight: Font.Bold }
        textFormat: Text.PlainText
    }
    HoverHandler { id: hover }
    TapHandler {
        id: tap
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: button.clicked()
    }
    Tip { shown: hover.hovered; text: button.label }

    Accessible.role: Accessible.Button
    Accessible.name: label
    Accessible.checked: on
    Accessible.onPressAction: clicked()
}
