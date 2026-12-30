// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

Rectangle {
    id: button

    property bool on: false
    property string label
    signal toggled(bool on)

    width: 42
    height: 24
    radius: 12
    color: on ? Theme.accent : Theme.surface3
    border { width: activeFocus ? 2 : Theme.outline; color: activeFocus ? Theme.focus : on ? Theme.accent : Theme.line }
    activeFocusOnTab: true
    Behavior on color { ColorAnimation { duration: Theme.quick } }
    Keys.onSpacePressed: toggled(!on)
    Keys.onReturnPressed: toggled(!on)

    Rectangle {
        x: button.on ? parent.width - width - 4 : 4
        anchors.verticalCenter: parent.verticalCenter
        width: 16
        height: 16
        radius: 8
        color: button.on ? Theme.accentFg : Theme.fgMuted
        Behavior on x { NumberAnimation { duration: Theme.quickMove; easing.type: Easing.OutCubic } }
    }
    TapHandler {
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: button.toggled(!button.on)
    }
    Accessible.role: Accessible.CheckBox
    Accessible.name: label
    Accessible.checkable: true
    Accessible.checked: on
    Accessible.onToggleAction: toggled(!on)
    Accessible.onPressAction: toggled(!on)
}
