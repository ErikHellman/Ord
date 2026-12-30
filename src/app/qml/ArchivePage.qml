// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The files of an archive as a tree, in place of the editor.
FocusScope {
    id: page

    required property Pane pane
    required property Document document
    required property ArchiveViewer file
    readonly property real zoom: Settings.zoom
    readonly property int line: Math.round(26 * zoom)

    function takeFocus(): void {
        rows.forceActiveFocus();
        if (rows.currentIndex < 0 && rows.count > 0)
            rows.currentIndex = 0;
    }

    ListView {
        id: rows
        anchors { fill: parent; leftMargin: 12; rightMargin: 12; topMargin: notice.visible ? 48 : 10; bottomMargin: 2 }
        clip: true
        focus: true
        model: page.file.model
        currentIndex: -1
        onCurrentIndexChanged: page.file.row = currentIndex
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 0
        keyNavigationEnabled: false
        opacity: page.file.ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        onContentYChanged: if (moving) bar.rest()
        footer: Item { width: 1; height: 44 } // for the bar

        function go(row: int): void {
            currentIndex = Math.max(0, Math.min(count - 1, row));
            positionViewAtIndex(currentIndex, ListView.Contain);
        }
        Keys.onPressed: event => {
            const row = currentIndex;
            const some = Math.max(1, Math.floor(height / page.line) - 1);
            const files = page.file.model;
            const open = files.isOpen(row);
            const all = (event.modifiers & Qt.AltModifier) !== 0;
            if (event.key === Qt.Key_Down)
                go(row + 1);
            else if (event.key === Qt.Key_Up)
                go(row - 1);
            else if (event.key === Qt.Key_PageDown)
                go(row + some);
            else if (event.key === Qt.Key_PageUp)
                go(row - some);
            else if (event.key === Qt.Key_Home)
                go(0);
            else if (event.key === Qt.Key_End)
                go(count - 1);
            else if (event.key === Qt.Key_Left && open)
                files.setOpen(row, false, all);
            else if (event.key === Qt.Key_Left && files.parentOf(row) >= 0)
                go(files.parentOf(row));
            else if (event.key === Qt.Key_Right && open && !all)
                go(row + 1);
            else if (event.key === Qt.Key_Right)
                files.setOpen(row, true, all);
            else if (event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                files.setOpen(row, !open, all);
            else
                return;
            event.accepted = true;
        }

        add: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.quick } }
        displaced: Transition {
            NumberAnimation { property: "y"; duration: Theme.quickMove; easing.type: Easing.OutCubic }
            NumberAnimation { property: "opacity"; to: 1; duration: Theme.quick }
        }

        delegate: Item {
            id: row

            required property int index
            required property string name
            required property bool folder
            required property bool open
            required property int level
            required property string icon
            required property int ink
            required property string size
            required property bool link
            readonly property bool ringed: ListView.isCurrentItem && rows.activeFocus && Window.active

            width: ListView.view.width
            height: page.line
            ListView.onPooled: opacity = 1
            ListView.onReused: opacity = 1

            Rectangle {
                anchors.fill: parent
                radius: 8
                visible: row.ringed || hover.hovered || row.ListView.isCurrentItem
                color: row.ringed ? Theme.surface2 : Qt.alpha(Theme.surface2, 0.6)
                border { width: row.ringed ? 2 : 0; color: Theme.focus }
            }
            Item {
                x: 6 + row.level * 14 * page.zoom
                width: parent.width - x - 10
                height: parent.height
                Icon {
                    visible: row.folder
                    anchors.verticalCenter: parent.verticalCenter
                    width: 12 * page.zoom; height: width
                    name: "chevron-right"
                    color: Theme.fgMuted
                    rotation: row.open ? 90 : 0
                    Behavior on rotation { NumberAnimation { duration: Theme.quickMove; easing.type: Easing.OutCubic } }
                }
                Icon {
                    id: picture
                    x: 15 * page.zoom
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16 * page.zoom; height: width
                    name: row.icon
                    thickness: 1.4
                    color: row.folder ? Theme.accentInk : row.ink >= 0 ? Theme.syntax[row.ink] : Theme.fgMuted
                }
                Text {
                    anchors { left: picture.right; leftMargin: 7; right: amount.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    elide: Text.ElideMiddle
                    text: row.name
                    color: Theme.fg
                    font { family: Theme.font; pixelSize: 13 * page.zoom; weight: Font.DemiBold; italic: row.link }
                    textFormat: Text.PlainText
                }
                Text {
                    id: amount
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    text: row.link ? qsTr("link") : row.size
                    color: Theme.fgMuted
                    font { family: Theme.font; pixelSize: 12 * page.zoom; weight: Font.DemiBold; features: { "tnum": 1 } }
                    textFormat: Text.PlainText
                }
            }
            HoverHandler { id: hover }
            TapHandler {
                onPressedChanged: {
                    if (pressed) {
                        rows.currentIndex = row.index;
                        rows.forceActiveFocus();
                    }
                }
                onTapped: page.file.model.setOpen(row.index, !row.open, (point.modifiers & Qt.AltModifier) !== 0)
            }
            Accessible.role: Accessible.TreeItem
            Accessible.name: (row.folder ? qsTr("%1, folder").arg(row.name) : row.name) + ", " + amount.text
            Accessible.focusable: true
            Accessible.focused: row.ringed
            Accessible.description: [
                row.folder ? (row.open ? qsTr("expanded") : qsTr("collapsed")) : "",
                row.level > 0 ? qsTr("level %1").arg(row.level + 1) : ""
            ].filter(part => part !== "").join(", ")
            Accessible.onPressAction: page.file.model.setOpen(row.index, !row.open)
        }
        Accessible.role: Accessible.Tree
        Accessible.name: qsTr("Files in %1").arg(page.document.name)
    }
    ScrollThumb { list: rows }
    PanelNotice { id: notice; text: page.file.notice }
    PageBar {
        id: bar
        pane: page.pane
        visible: page.file.ready
        StatusItem { text: page.file.format; name: qsTr("Format"); pill: true }
        StatusItem { text: page.file.summary; name: qsTr("Files") }
        StatusItem { text: qsTr("%1 unpacked").arg(page.file.size); name: qsTr("Size") }
    }
}
