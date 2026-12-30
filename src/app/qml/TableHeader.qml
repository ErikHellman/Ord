// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The names of the columns above a table. A click sorts, the button filters, and the edge changes
// the width.
Item {
    id: header

    required property TableView view
    required property TablePreview table
    property int marked: -1 // the filter button with the keyboard
    signal filterWanted(int column, Item opener)
    signal rowsWanted

    height: view.headerHeight
    clip: true

    function enter(): void {
        marked = view.firstColumn;
        forceActiveFocus();
    }
    function openMarked(): void {
        const cell = cells.itemAt(marked - view.firstColumn);
        if (cell)
            filterWanted(marked, cell.opener);
    }
    onActiveFocusChanged: if (!activeFocus) marked = -1
    Keys.onPressed: event => {
        const last = view.firstColumn + view.shownColumns - 1;
        if (event.key === Qt.Key_Left)
            marked = Math.max(0, marked - 1);
        else if (event.key === Qt.Key_Right)
            marked = view.widthOf(marked + 1) > 0 ? marked + 1 : marked;
        else if (event.key === Qt.Key_Space || event.key === Qt.Key_Return)
            openMarked();
        else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Up || event.key === Qt.Key_Down)
            rowsWanted();
        else
            return;
        if (marked >= 0)
            view.showColumn(marked);
        event.accepted = true;
    }

    Rectangle { anchors.fill: parent; color: Theme.currentLine }
    Item {
        id: names
        x: view.gutterWidth
        width: parent.width - x
        height: parent.height
        clip: true

        Repeater {
            id: cells
            model: header.view.shownColumns
            Item {
                id: cell
                required property int index
                readonly property int column: header.view.firstColumn + index
                readonly property int order: { header.table.revision; return header.table.orderOf(column); }
                readonly property bool filtered: { header.table.revision; return header.table.isFilteredBy(column); }
                readonly property bool number: { header.table.revision; return header.table.isNumber(column); }
                readonly property alias opener: opener

                x: { header.view.places; return header.view.leftOf(column) - header.view.gutterWidth; }
                width: { header.view.places; return header.view.widthOf(column); }
                height: header.height

                Rectangle {
                    anchors { fill: parent; margins: 2 }
                    radius: 8
                    color: Theme.surface3
                    opacity: tap.pressed ? 1 : hover.hovered ? 0.6 : 0
                    Behavior on opacity { NumberAnimation { duration: Theme.quick } }
                }
                Text {
                    id: title
                    readonly property real room: cell.width - 20 - opener.width + 4 - (arrow.visible ? 14 : 0)
                    x: cell.number ? 10 + Math.max(0, room - implicitWidth) : 10
                    width: Math.max(0, Math.min(implicitWidth, room))
                    anchors.verticalCenter: parent.verticalCenter
                    text: { header.table.revision; return header.table.nameOf(cell.column); }
                    elide: Text.ElideRight
                    color: cell.order !== 0 ? Theme.accentInk : Theme.fg
                    font: header.view.headerFont
                    textFormat: Text.PlainText
                }
                Icon {
                    id: arrow
                    visible: cell.order !== 0
                    anchors { left: title.right; leftMargin: 3; verticalCenter: parent.verticalCenter }
                    width: 11
                    height: 11
                    name: "chevron-down"
                    rotation: cell.order > 0 ? 180 : 0
                    color: Theme.accentInk
                    Behavior on rotation { NumberAnimation { duration: Theme.quickMove; easing.type: Easing.OutCubic } }
                }
                HoverHandler { id: hover }
                TapHandler {
                    id: tap
                    gesturePolicy: TapHandler.ReleaseWithinBounds
                    onTapped: header.table.sortNext(cell.column)
                }
                Tip { shown: hover.hovered && title.truncated && !opener.hovered; text: title.text }
                Accessible.role: Accessible.ColumnHeader
                Accessible.name: title.text
                Accessible.description: cell.order > 0 ? qsTr("Sorted ascending") : cell.order < 0 ? qsTr("Sorted descending") : ""
                Accessible.onPressAction: header.table.sortNext(cell.column)

                Rectangle {
                    id: opener
                    readonly property bool marked: header.marked === cell.column
                    readonly property alias hovered: over.hovered
                    anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
                    width: 20
                    height: 20
                    radius: 6
                    color: cell.filtered ? Theme.accent : Theme.surface3
                    border { width: marked ? 2 : 0; color: Theme.focus }
                    // Quiet until the pointer is near
                    opacity: cell.filtered || marked ? 1 : over.hovered ? 1 : hover.hovered ? 0.7 : 0.001
                    Behavior on opacity { NumberAnimation { duration: Theme.quick } }
                    Icon {
                        anchors.centerIn: parent
                        width: 13
                        height: 13
                        name: "filter"
                        color: cell.filtered ? Theme.accentFg : Theme.fg
                    }
                    HoverHandler { id: over }
                    TapHandler {
                        gesturePolicy: TapHandler.ReleaseWithinBounds
                        onTapped: header.filterWanted(cell.column, opener)
                    }
                    Accessible.role: Accessible.ButtonMenu
                    Accessible.name: qsTr("Filter %1").arg(title.text)
                    Accessible.checked: cell.filtered
                    Accessible.onPressAction: header.filterWanted(cell.column, opener)
                }
                Item { // the edge
                    anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
                    width: 6
                    Rectangle {
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        width: 2
                        height: parent.height - 14
                        radius: 1
                        color: drag.active || edge.hovered ? Theme.accent : Theme.line
                    }
                    HoverHandler { id: edge; cursorShape: Qt.SplitHCursor }
                    DragHandler {
                        id: drag
                        target: null
                        yAxis.enabled: false
                        dragThreshold: 0
                        cursorShape: Qt.SplitHCursor
                        property real before
                        property int column
                        onActiveChanged: { column = cell.column; before = header.view.widthOf(column); }
                        onCentroidChanged: if (active) header.view.setWidthOf(column, before + centroid.scenePosition.x - centroid.scenePressPosition.x)
                    }
                    TapHandler {
                        gesturePolicy: TapHandler.ReleaseWithinBounds
                        onDoubleTapped: header.view.fitColumn(cell.column)
                    }
                }
            }
        }
    }
    Rectangle {
        anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
        height: 1
        color: Theme.line
    }
}
