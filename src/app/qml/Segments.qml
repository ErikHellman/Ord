// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// One choice of a few, with a pill that slides to it
Rectangle {
    id: segments

    property var options: [] // of names
    property int current: 0
    property string label
    signal chosen(int index)

    width: row.width + 6
    height: 30
    radius: 15
    color: Theme.surface2
    border { width: activeFocus ? 2 : 0; color: Theme.focus }
    activeFocusOnTab: true
    Keys.onLeftPressed: if (current > 0) chosen(current - 1)
    Keys.onRightPressed: if (current < options.length - 1) chosen(current + 1)

    Rectangle {
        readonly property Item choice: { row.width; return all.count > segments.current ? all.itemAt(segments.current) : null }
        visible: choice !== null
        x: 3 + (choice ? choice.x : 0)
        y: 3
        width: choice ? choice.width : 0
        height: 24
        radius: 12
        color: Theme.accentSoft
        border.color: Theme.accent
        Behavior on x { enabled: Theme.moves; SpringAnimation { spring: 5; damping: 0.42; epsilon: 0.3 } }
        Behavior on width { NumberAnimation { duration: Theme.quickMove; easing.type: Easing.OutCubic } }
    }
    Row {
        id: row
        x: 3
        y: 3
        Repeater {
            id: all
            model: segments.options
            Item {
                id: option
                required property int index
                required property string modelData
                readonly property bool current: segments.current === index
                width: words.implicitWidth + 24
                height: 24
                Text {
                    id: words
                    anchors.centerIn: parent
                    text: option.modelData
                    color: option.current ? Theme.accentInk : hover.hovered ? Theme.fg : Theme.fgMuted
                    font { family: Theme.font; pixelSize: 13; weight: Font.Bold }
                    textFormat: Text.PlainText
                }
                HoverHandler { id: hover }
                TapHandler { onTapped: segments.chosen(option.index) }
                Accessible.role: Accessible.RadioButton
                Accessible.name: option.modelData
                Accessible.checked: option.current
                Accessible.focusable: true
                Accessible.focused: segments.activeFocus && option.current // the keys move the choice
                Accessible.onPressAction: segments.chosen(option.index)
            }
        }
    }
    Accessible.role: Accessible.Grouping
    Accessible.name: label
}
