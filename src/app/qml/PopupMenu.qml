// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// A list of choices above the item that opened it, or below it if there is no space. A click beside it closes it.
Item {
    id: menu

    property alias choices: rows.model
    required property Item item
    property int marked: -1
    signal chosen(int index)
    signal closed

    anchors.fill: parent
    z: 50
    focus: true
    Component.onCompleted: {
        marked = Math.max(0, choices.findIndex(choice => choice.checked));
        forceActiveFocus();
    }
    Keys.onPressed: event => {
        const count = rows.count;
        if (event.key === Qt.Key_Down)
            marked = (marked + 1) % count;
        else if (event.key === Qt.Key_Up)
            marked = (marked + count - 1) % count;
        else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space)
            chosen(marked);
        else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Tab)
            closed();
        event.accepted = true;
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: menu.closed()
        onWheel: event => event.accepted = true
    }
    Rectangle {
        id: card
        readonly property point place: menu.item.mapToItem(menu, 0, 0)
        x: Math.max(8, Math.min(place.x, menu.width - width - 8))
        readonly property bool below: place.y < menu.height / 2
        readonly property real space: (below ? menu.height - place.y - menu.item.height : place.y) - 16
        y: below ? place.y + menu.item.height + 8 : place.y - height - 8
        width: column.width + 12
        height: Math.min(space, column.height + 12)
        radius: 12
        color: Theme.surface
        border.color: Theme.line
        transformOrigin: below ? Item.Top : Item.Bottom
        NumberAnimation on opacity { from: 0; to: 1; duration: Theme.quick }
        NumberAnimation on scale { from: 0.96; to: 1; duration: Theme.quickMove; easing.type: Easing.OutCubic }

        MouseArea { anchors.fill: parent } // a click between the rows does nothing
        Flickable {
            id: scroller
            anchors { fill: parent; margins: 6 }
            contentHeight: column.height
            clip: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            readonly property real wanted: menu.marked * 28
            onWantedChanged: contentY = Math.max(wanted + 28 - height, Math.min(contentY, wanted))
        Column {
            id: column
            Repeater {
                id: rows
                Item {
                    id: row
                    required property var modelData
                    required property int index
                    width: Math.min(Math.max(150, widths.widest), menu.width - 28)
                    height: 28
                    Rectangle {
                        anchors.fill: parent
                        radius: 8
                        color: Theme.accentSoft
                        visible: menu.marked === row.index
                    }
                    Text {
                        id: label
                        x: 28
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 36
                        elide: Text.ElideMiddle
                        text: row.modelData.label
                        color: menu.marked === row.index ? Theme.accentInk : Theme.fg
                        font { family: Theme.font; pixelSize: 13; weight: Font.DemiBold }
                        textFormat: Text.PlainText
                        Component.onCompleted: widths.widest = Math.max(widths.widest, implicitWidth + 42)
                    }
                    Icon {
                        x: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: 14
                        height: 14
                        name: "check"
                        color: Theme.accentInk
                        visible: row.modelData.checked
                    }
                    HoverHandler { onHoveredChanged: if (hovered) menu.marked = row.index }
                    TapHandler { onTapped: menu.chosen(row.index) }
                    Accessible.role: Accessible.MenuItem
                    Accessible.name: row.modelData.label
                    Accessible.checked: row.modelData.checked
                    Accessible.onPressAction: menu.chosen(row.index)
                }
            }
        }
        }
        QtObject { id: widths; property real widest: 0 }
    }
}
