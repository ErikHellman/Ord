// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

Rectangle {
    id: button

    property string text
    property bool main: false
    property bool danger: false
    signal clicked

    width: caption.implicitWidth + 26
    height: 28
    radius: 14
    opacity: enabled ? 1 : 0.45
    color: main ? Theme.accent : tap.pressed || hover.hovered ? Theme.surface3 : Theme.surface2
    border { width: activeFocus ? 2 : 0; color: Theme.focus }
    scale: tap.pressed ? 0.96 : 1
    activeFocusOnTab: true
    Behavior on scale { NumberAnimation { duration: Theme.quickMove } }
    Keys.onSpacePressed: clicked()
    Keys.onReturnPressed: clicked()

    Text {
        id: caption
        anchors.centerIn: parent
        text: button.text
        color: button.main ? Theme.accentFg : button.danger ? Theme.danger : Theme.fg
        font { family: Theme.font; pixelSize: 13; weight: Font.Bold }
        textFormat: Text.PlainText
    }
    HoverHandler { id: hover }
    TapHandler {
        id: tap
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: button.clicked()
    }
    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.onPressAction: clicked()
}
