// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// A large file or live output, in place of the editor.
FocusScope {
    id: page

    required property Pane pane
    required property Document document
    required property LargeFile file

    function takeFocus(): void {
        view.forceActiveFocus();
    }

    LargeView {
        id: view
        anchors { fill: parent; leftMargin: 7; rightMargin: 7; topMargin: 12; bottomMargin: 2 }
        focus: true
        clip: true
        file: page.file
        font { family: Settings.fontFamily; pixelSize: Settings.fontSize }
        wrap: Settings.wrap
        lineNumbers: Settings.lineNumbers
        topInset: findBar.active ? findBar.height + 8 : 0
        bottomInset: 44
        textColor: Theme.fg
        caretColor: Theme.focus
        selectionColor: Theme.selection
        currentLineColor: Theme.currentLine
        matchColor: Theme.accentSoft
        matchBorderColor: Theme.accent
        gutterColor: Theme.gutter
        onMenuWanted: at => {
            clicked.x = at.x;
            clicked.y = at.y;
            page.pane.menuWanted("edit", clicked);
        }
        Item { id: clicked; height: 20 }
        Speaker { text: view.activeFocus ? view.caretLine : "" }
        Accessible.role: Accessible.Document
        Accessible.name: qsTr("Text of %1").arg(page.document.name)
        Accessible.description: view.place
        Keys.onEscapePressed: event => {
            if (page.document.problem !== "")
                page.document.forgetProblem();
            else if (page.file.find.open)
                page.file.find.close();
            else
                event.accepted = false;
        }
    }
    Text {
        anchors.centerIn: parent
        visible: page.file.find.open && page.file.find.onlyMatches && page.file.find.status === qsTr("Not found")
        text: qsTr("No line matches")
        color: Theme.fgMuted
        font { family: Theme.font; pixelSize: 15 }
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
        // In a narrow window the lines go first, then the size.
        readonly property real room: page.width - 32
        readonly property real needed: place.width + readOnly.width + (edit.visible ? edit.width : 0) + (action.visible ? action.width : 0) + 8
        width: row.width + 8
        height: 28
        radius: 14
        color: Theme.surface2
        border { color: Theme.line; width: Theme.outline }
        property bool resting: false
        readonly property bool pointerNear: pointer.hovered && pointer.point.position.y > page.height - 76
            && Math.abs(pointer.point.position.x - page.width / 2) < width / 2 + 40
        opacity: (resting || (page.pane.workspace.isSplit && !page.pane.side.active)) && !pointerNear ? 0.35 : 1
        Behavior on opacity { NumberAnimation { duration: bar.resting ? Theme.medium : Theme.quick } }
        Timer { id: wake; interval: 1000; onTriggered: bar.resting = false }
        Connections {
            target: view
            function onScrolledByUser(): void {
                bar.resting = true;
                wake.restart();
            }
        }
        Row {
            id: row
            x: 4
            anchors.verticalCenter: parent.verticalCenter
            StatusItem {
                id: place
                text: view.place
                name: qsTr("Go to line")
                onClicked: { page.pane.side.activate(); page.pane.workspace.goToLine(); }
            }
            StatusItem {
                id: readOnly
                text: page.file.log ? qsTr("Read-only · %1 · %2").arg(page.file.log.part).arg(page.file.log.state)
                    : page.file.live ? qsTr("Live") : qsTr("Read-only")
                name: qsTr("State")
                pill: page.file.live
            }
            StatusItem {
                id: size
                visible: !page.file.log && bar.room > bar.needed + width
                text: page.file.size
                name: qsTr("Size")
            }
            StatusItem {
                visible: bar.room > bar.needed + size.width + width
                text: page.file.lines
                name: qsTr("Lines")
            }
            StatusItem {
                id: action
                visible: page.file.log !== null && page.file.log.action !== ""
                text: page.file.log ? page.file.log.action : ""
                name: text
                pill: true
                onClicked: page.file.log.act()
            }
            StatusItem {
                id: edit
                visible: page.file.canEdit
                text: qsTr("Edit")
                name: qsTr("Open in the editor")
                pill: true
                onClicked: page.document.editLarge()
            }
        }
    }
    HoverHandler { id: pointer }
}
