// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// One part of the status bar. One that opens something has a small arrow.
Item {
    id: item

    property string text
    property string name // for screen readers
    property bool opens: false
    property bool pill: false
    property real roomFor: 0 // the width that the text has at least
    readonly property alias hovered: hover.hovered
    signal clicked

    width: words.width + (opens ? 13 : 0) + 18
    height: 24

    Rectangle {
        anchors.fill: parent
        radius: 12
        color: item.pill ? Theme.accentSoft : Theme.surface3
        opacity: item.pill || tap.pressed ? 1 : hover.hovered ? 0.7 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
    }
    Text {
        id: words
        x: 9
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(implicitWidth, item.roomFor)
        text: item.text
        color: item.pill ? Theme.accentInk : Theme.fgMuted
        font { family: Theme.font; pixelSize: 12; weight: Font.DemiBold; features: { "tnum": 1 } }
        textFormat: Text.PlainText
    }
    Icon {
        visible: item.opens
        anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
        width: 11
        height: 11
        name: "chevron-down"
        color: words.color
    }
    HoverHandler { id: hover }
    TapHandler {
        id: tap
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: item.clicked()
    }
    Accessible.role: opens ? Accessible.ButtonMenu : Accessible.Button
    Accessible.name: name + ", " + text
    Accessible.onPressAction: clicked()
}
