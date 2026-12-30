// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick

Item {
    id: button

    enum Kind { Minimize, Maximize, Close }
    required property int kind
    required property color ink
    signal clicked

    width: 24
    height: 24

    Rectangle {
        anchors.fill: parent
        radius: 12
        color: button.ink
        opacity: tap.pressed ? 0.3 : hover.hovered ? 0.18 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
    }
    Rectangle {
        visible: button.kind === WindowButton.Minimize
        anchors.centerIn: parent
        width: 10; height: 1.5
        color: button.ink
    }
    Rectangle {
        visible: button.kind === WindowButton.Maximize
        anchors.centerIn: parent
        width: 10; height: 10
        radius: 2
        color: "transparent"
        border { color: button.ink; width: 1.5 }
    }
    Repeater {
        model: button.kind === WindowButton.Close ? [45, -45] : []
        Rectangle {
            required property int modelData
            anchors.centerIn: parent
            width: 12; height: 1.5
            rotation: modelData
            antialiasing: true
            color: button.ink
        }
    }

    HoverHandler { id: hover }
    TapHandler { id: tap; onTapped: button.clicked() }
}
