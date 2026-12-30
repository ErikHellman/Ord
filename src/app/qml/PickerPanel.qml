// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// Floats over the top of the text: a field, and the rows that it finds.
Item {
    id: panel

    required property Picker picker
    readonly property real rowHeight: 30
    // The chosen row, because the keyboard stays in the field
    readonly property string spoken: picker.message !== "" ? picker.message
                                     : picker.count === 0 ? qsTr("No results")
                                     : rows.currentItem ? rows.currentItem.Accessible.name : ""
    readonly property real mostRows: picker.sections ? 14 : 8

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: panel.picker.cancel()
        onWheel: event => event.accepted = true
    }

    Rectangle {
        id: card
        anchors { top: parent.top; topMargin: 12; horizontalCenter: parent.horizontalCenter }
        width: Math.min(panel.picker.sections ? 600 : 520, panel.width - 24)
        height: 46 + (panel.picker.message !== "" || panel.picker.count === 0
                      ? 38 : Math.min(rows.contentHeight, panel.mostRows * panel.rowHeight, panel.height - 120) + 9)
        radius: 12
        color: Theme.surface2
        border { color: Theme.focus; width: 2 }
        clip: true
        transformOrigin: Item.Top

        Component.onCompleted: {
            input.forceActiveFocus();
            appear.start();
        }
        ParallelAnimation {
            id: appear
            NumberAnimation { target: card; property: "opacity"; from: 0; to: 1; duration: Theme.quick }
            NumberAnimation { target: card; property: "scale"; from: 0.96; to: 1; duration: Theme.quickMove; easing.type: Easing.OutCubic }
        }

        MouseArea { anchors.fill: parent }
        Icon {
            id: symbol
            visible: panel.picker.symbol !== ""
            anchors { left: parent.left; leftMargin: 14; verticalCenter: input.verticalCenter }
            width: 18; height: 18
            name: panel.picker.symbol
            color: Theme.accentInk
        }
        TextInput {
            id: input
            anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: symbol.visible ? 40 : 16; rightMargin: 16; topMargin: 4 }
            height: 38
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            text: panel.picker.text
            color: Theme.fg
            selectionColor: Theme.selection
            selectedTextColor: Theme.fg
            selectByMouse: true
            font { family: Theme.font; pixelSize: 15 }
            onTextEdited: panel.picker.text = text
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                    panel.picker.choose(panel.picker.current, (event.modifiers & Qt.AltModifier) !== 0);
                else if (event.key === Qt.Key_Alt) {
                    aside.held = true;
                    return;
                } else if (event.key === Qt.Key_Escape)
                    panel.picker.cancel();
                else if (event.key === Qt.Key_Up || event.key === Qt.Key_Backtab)
                    panel.picker.step(false);
                else if (event.key === Qt.Key_Down || event.key === Qt.Key_Tab)
                    panel.picker.step(true);
                else
                    return;
                event.accepted = true;
            }
            Keys.onReleased: event => { if (event.key === Qt.Key_Alt) aside.held = false }
            onActiveFocusChanged: aside.held = false
            cursorDelegate: Rectangle {
                width: 2
                color: Theme.focus
                visible: input.activeFocus
            }
            Accessible.name: panel.picker.hint
            Speaker { text: panel.spoken }
            Accessible.description: panel.picker.count === 1 ? qsTr("1 result") : qsTr("%1 results").arg(panel.picker.count)

            Text {
                anchors.fill: parent
                verticalAlignment: Text.AlignVCenter
                visible: input.text === "" && input.preeditText === ""
                text: panel.picker.hint
                color: Theme.fgMuted
                elide: Text.ElideRight
                font: input.font
                textFormat: Text.PlainText
            }
        }
        Text {
            id: aside
            property bool held: false
            anchors { right: input.right; verticalCenter: input.verticalCenter }
            text: panel.picker.aside ? qsTr("To the side") : qsTr("Alt+↵ to the side")
            color: Theme.accentInk
            opacity: held || panel.picker.aside ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.quick } }
            font { family: Theme.font; pixelSize: 12; weight: Font.Bold }
            textFormat: Text.PlainText
        }
        Rectangle {
            id: hairline
            anchors { left: parent.left; right: parent.right; top: input.bottom; leftMargin: 2; rightMargin: 2 }
            height: 1
            color: Theme.line
        }
        Text {
            anchors { left: parent.left; leftMargin: 16; right: parent.right; rightMargin: 16; top: hairline.bottom }
            height: 38
            verticalAlignment: Text.AlignVCenter
            visible: panel.picker.message !== "" || panel.picker.count === 0
            text: panel.picker.message !== "" ? panel.picker.message : qsTr("Nothing has this name.")
            color: panel.picker.failed ? Theme.danger : Theme.fgMuted
            font { family: Theme.font; pixelSize: 13; weight: Font.DemiBold }
            textFormat: Text.PlainText
        }
        ListView {
            id: rows
            anchors { left: parent.left; right: parent.right; top: hairline.bottom; bottom: parent.bottom
                      leftMargin: 6; rightMargin: 6; topMargin: 4; bottomMargin: 6 }
            visible: panel.picker.message === ""
            model: panel.picker
            currentIndex: panel.picker.current
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            reuseItems: true
            highlightMoveDuration: 0
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

            section.property: panel.picker.sections ? "section" : ""
            section.delegate: Text {
                required property string section
                height: 30
                leftPadding: 10
                verticalAlignment: Text.AlignBottom
                bottomPadding: 4
                text: section
                color: Theme.fgMuted
                font { family: Theme.font; pixelSize: 11; weight: Font.ExtraBold; capitalization: Font.AllUppercase; letterSpacing: 0.7 }
            }

            delegate: Item {
                id: row
                required property int index
                required property string name
                required property string title
                required property string detail
                required property var keys
                required property bool checked
                readonly property bool selected: panel.picker.current === index

                width: ListView.view.width
                height: panel.rowHeight

                Rectangle {
                    anchors.fill: parent
                    radius: 8
                    color: row.selected ? Theme.accentSoft : Theme.surface3
                    opacity: row.selected ? 1 : hover.hovered ? 0.6 : 0
                }
                Text {
                    id: title
                    anchors { left: parent.left; leftMargin: 10; verticalCenter: parent.verticalCenter }
                    width: Math.min(implicitWidth, row.width - caps.width - 30)
                    text: row.title
                    textFormat: Text.StyledText
                    color: Theme.fg
                    elide: Text.ElideRight
                    font { family: Theme.font; pixelSize: 13; weight: Font.DemiBold }
                }
                Text {
                    anchors { left: title.right; leftMargin: 8; right: caps.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    text: row.detail
                    textFormat: Text.StyledText
                    color: Theme.fgMuted
                    elide: Text.ElideMiddle
                    font { family: Theme.font; pixelSize: 12 }
                }
                Row {
                    id: caps
                    anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                    spacing: 3
                    Icon {
                        visible: row.checked
                        anchors.verticalCenter: parent.verticalCenter
                        name: "check"
                        color: Theme.accentInk
                    }
                    Repeater {
                        model: row.keys
                        KeyCap { required property string modelData; text: modelData }
                    }
                }
                HoverHandler { id: hover }
                TapHandler { onTapped: point => panel.picker.choose(row.index, (point.modifiers & Qt.AltModifier) !== 0) }
                Accessible.role: Accessible.ListItem
                Accessible.name: row.name + (row.keys.length > 0 ? ", " + row.keys.join("+") : "")
                Accessible.selected: selected
                Accessible.onPressAction: panel.picker.choose(row.index)
            }
        }
        ScrollThumb { list: rows }
    }
}
