// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The bytes of a file, in place of the editor.
FocusScope {
    id: page

    required property Pane pane
    required property Document document
    required property HexViewer file

    function takeFocus(): void {
        view.forceActiveFocus();
    }

    HexView {
        id: view
        anchors { fill: parent; leftMargin: 7; rightMargin: 7; topMargin: 12; bottomMargin: 2 }
        focus: true
        clip: true
        file: page.file
        font { family: Settings.fontFamily; pixelSize: Settings.fontSize }
        topInset: findBar.active ? findBar.height + 8 : 0
        bottomInset: 44
        textColor: Theme.fg
        caretColor: Theme.focus
        selectionColor: Theme.selection
        changedColor: Theme.accentSoft
        gutterColor: Theme.gutter
        onMenuWanted: at => {
            clicked.x = at.x;
            clicked.y = at.y;
            page.pane.menuWanted("edit", clicked);
        }
        Item { id: clicked; height: 20 }
        Keys.onEscapePressed: {
            if (page.document.problem !== "")
                page.document.forgetProblem();
            else
                page.file.find.close();
        }
        Accessible.role: Accessible.Table
        Accessible.name: qsTr("Bytes of %1").arg(page.document.name)
        Accessible.description: page.file.place
    }
    Loader {
        id: findBar
        anchors { top: parent.top; topMargin: 12; horizontalCenter: parent.horizontalCenter }
        active: page.file.find.open
        Component.onCompleted: setSource("FindBar.qml", {
            width: Qt.binding(() => Math.min(560, page.width - 24)),
            search: page.file.find
        })
        onLoaded: item.closed.connect(() => page.takeFocus())
    }
    ScrollMark {
        anchors { right: parent.right; rightMargin: 3; top: parent.top; topMargin: 18; bottom: parent.bottom; bottomMargin: 18 }
        editor: view
    }

    Rectangle {
        id: bar
        anchors { bottom: parent.bottom; bottomMargin: 8; horizontalCenter: parent.horizontalCenter }
        width: row.width + 8
        height: 28
        radius: 14
        color: Theme.surface2
        border.color: Theme.line
        opacity: page.pane.workspace.isSplit && !page.pane.side.active ? 0.35 : 1
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        Row {
            id: row
            x: 4
            anchors.verticalCenter: parent.verticalCenter
            StatusItem {
                text: page.file.place
                name: qsTr("Go to offset")
                onClicked: { page.pane.side.activate(); page.pane.workspace.goToLine(); }
            }
            StatusItem {
                visible: text !== ""
                text: page.file.selection
                name: qsTr("Selected")
            }
            StatusItem {
                visible: page.width > 460
                text: page.file.size
                name: qsTr("Size")
            }
            StatusItem {
                text: page.file.editing ? qsTr("Typing changes bytes") : qsTr("Read-only")
                name: qsTr("State")
                pill: page.file.editing
                onClicked: { page.pane.side.activate(); page.pane.workspace.toggleHexEditing(); }
            }
        }
    }
}
