// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The files of the window as a tree.
FocusScope {
    id: sidebar

    required property Workspace workspace
    readonly property FolderModel folder: workspace.folder
    readonly property int line: 26
    property bool finding: false
    // Where the user types a name: a row, or -1 for the top of the folder, and -2 for nowhere
    property int naming: -2
    property bool namingNew: false
    signal menuWanted(Item opener)
    signal editorWanted

    onActiveFocusChanged: workspace.sidebarActive = activeFocus
    Component.onDestruction: workspace.sidebarActive = false

    function focusRows(): void {
        rows.forceActiveFocus();
        if (rows.currentIndex < 0 && rows.count > 0)
            rows.currentIndex = 0;
    }
    function openMenu(row: int, opener: Item): void {
        workspace.setMenuRow(row);
        menuWanted(opener);
    }
    function name(row: int, isNew: bool): void {
        if (isNew && row >= 0)
            folder.setOpen(row, true);
        namingNew = isNew;
        naming = row;
        rows.positionViewAtIndex(Math.max(0, row), ListView.Contain);
        if (row < 0)
            rows.positionViewAtBeginning();
    }
    function named(row: int, text: string): void {
        naming = -2;
        focusRows();
        if (text === "")
            return;
        if (namingNew)
            workspace.newFile(row, text);
        else
            workspace.renameRow(row, text);
    }
    function markColor(mark: int): color {
        const ink = mark === FolderModel.Conflict ? Theme.danger : mark === FolderModel.Changed ? Theme.accentInk : Theme.ok;
        return Qt.tint(ink, Qt.alpha(Theme.fg, 0.15));
    }

    Connections {
        target: sidebar.workspace
        function onFolderSearchWanted(): void {
            sidebar.workspace.countSidebarFind();
            sidebar.finding = true;
            if (find.item)
                find.item.takeFocus();
        }
        function onNameWanted(row: int, newFile: bool): void { sidebar.name(row, newFile) }
    }
    Connections {
        target: sidebar.folder
        function onRevealed(row: int): void {
            rows.currentIndex = row;
            rows.positionViewAtIndex(row, ListView.Contain);
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: 20
        color: Qt.tint(Theme.canvas, Qt.alpha(Theme.surface, 0.55))
        border { color: Theme.line; width: Theme.outline }
    }
    Item {
        id: header
        anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 16; rightMargin: 8 }
        height: 42
        Text {
            id: title
            anchors { left: parent.left; verticalCenter: parent.verticalCenter }
            width: Math.min(Math.ceil(implicitWidth), refresh.x - 6 - (host.visible ? Math.min(60, host.implicitWidth + 6) : 0))
            text: sidebar.folder ? sidebar.folder.name : ""
            elide: Text.ElideMiddle
            color: Theme.fg
            font { family: Theme.font; pixelSize: 13; weight: Font.Bold }
            textFormat: Text.PlainText
            HoverHandler { id: over }
            Tip { shown: over.hovered; text: sidebar.folder ? sidebar.folder.shownPath : "" }
        }
        Text {
            id: host
            anchors { left: title.right; leftMargin: 6; right: refresh.left; rightMargin: 6; baseline: title.baseline }
            visible: text !== ""
            text: sidebar.folder ? sidebar.folder.host : ""
            elide: Text.ElideRight
            color: Theme.fgMuted
            font { family: Theme.font; pixelSize: 12; weight: Font.DemiBold }
            textFormat: Text.PlainText
        }
        IconButton {
            id: refresh
            visible: host.visible
            anchors { right: add.left; verticalCenter: parent.verticalCenter }
            width: visible ? 28 : 0
            icon: "refresh"
            label: qsTr("Read the folder again")
            onClicked: sidebar.folder.refresh()
        }
        IconButton {
            id: add
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            icon: "new-file"
            label: qsTr("New file in this folder")
            onClicked: sidebar.name(-1, true)
        }
    }
    Loader {
        id: find
        anchors { left: parent.left; right: parent.right; top: header.bottom; leftMargin: 10; rightMargin: 10 }
        active: sidebar.finding
        height: active ? 32 : 0
        sourceComponent: Field {
            id: field
            property int from: rows.currentIndex
            height: 26
            hint: qsTr("Find in folder")
            endMargin: 84
            Component.onCompleted: {
                text = sidebar.folder.query;
                takeFocus();
            }
            onEdited: sidebar.folder.search(text, from)
            onStepped: down => sidebar.folder.nextMatch(down)
            onSubmitted: shift => {
                sidebar.finding = false;
                sidebar.focusRows();
            }
            Keys.onEscapePressed: {
                rows.currentIndex = from;
                rows.positionViewAtIndex(from, ListView.Contain);
                sidebar.finding = false;
                sidebar.focusRows();
            }
            input.onActiveFocusChanged: if (!input.activeFocus) sidebar.finding = false
            Text {
                anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                visible: field.text !== ""
                readonly property int count: sidebar.folder.matches
                text: count > 0 ? qsTr("%1 of %2").arg(sidebar.folder.match).arg(count) : qsTr("No matches")
                color: count > 0 ? Theme.fgMuted : Theme.danger
                font { family: Theme.font; pixelSize: 12; weight: Font.DemiBold }
            }
            NumberAnimation on opacity { from: 0; to: 1; duration: Theme.quick }
        }
    }
    Column {
        anchors { left: parent.left; right: parent.right; top: find.bottom; margins: 16 }
        spacing: 10
        z: 1
        Text {
            width: parent.width
            visible: text !== ""
            wrapMode: Text.Wrap
            text: !sidebar.folder ? "" : sidebar.folder.problem !== "" ? sidebar.folder.problem
                : sidebar.folder.waits ? qsTr("Not connected to %1.").arg(sidebar.folder.host)
                : slow.passed ? qsTr("Connecting to %1…").arg(sidebar.folder.host) : ""
            color: Theme.fgMuted
            font { family: Theme.font; pixelSize: 13 }
            textFormat: Text.PlainText
        }
        PushButton {
            visible: sidebar.folder !== null && (sidebar.folder.waits || slow.passed)
            text: slow.passed ? qsTr("Cancel") : qsTr("Connect")
            main: !slow.passed
            onClicked: slow.passed ? sidebar.folder.cancelConnection() : sidebar.folder.connectNow()
        }
    }
    Timer {
        id: slow
        readonly property bool wanted: sidebar.folder !== null && sidebar.folder.connecting && rows.count === 0
        property bool passed: false
        interval: 300
        running: wanted && !passed
        onTriggered: passed = true
        onWantedChanged: if (!wanted) passed = false
    }

    Loader { // the name of a new file in this folder
        id: newName
        anchors { left: parent.left; right: parent.right; top: find.bottom; leftMargin: 10; rightMargin: 10 }
        active: sidebar.naming === -1
        height: item ? item.implicitHeight + 6 : 0
        sourceComponent: NameField {
            problem: text => sidebar.folder.nameProblem(-1, text)
            onAccepted: text => sidebar.named(-1, text)
            onCancelled: sidebar.named(-1, "")
        }
    }

    ListView {
        id: rows
        anchors { left: parent.left; right: parent.right; top: newName.bottom; bottom: parent.bottom; leftMargin: 8; rightMargin: 8; bottomMargin: 10 }
        clip: true
        focus: true
        model: sidebar.folder
        currentIndex: -1
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 0
        keyNavigationEnabled: false
        footer: Item { // the empty area below the rows
            width: rows.width
            height: Math.max(sidebar.line, rows.height - rows.count * sidebar.line - 1)
            TapHandler {
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onPressedChanged: {
                    if (!pressed)
                        return;
                    sidebar.focusRows();
                    if (point.pressedButtons & Qt.RightButton) {
                        clicked.x = point.position.x;
                        clicked.y = point.position.y;
                        sidebar.openMenu(-1, clicked);
                    }
                }
            }
            Item { id: clicked; height: 1 }
        }

        function go(row: int): void {
            currentIndex = Math.max(0, Math.min(count - 1, row));
            positionViewAtIndex(currentIndex, ListView.Contain);
        }
        Keys.onPressed: event => {
            if (sidebar.naming !== -2)
                return; // what the field for the name does not use
            const row = currentIndex;
            const page = Math.max(1, Math.floor(height / sidebar.line) - 1);
            const open = sidebar.folder.isOpen(row);
            if (event.key === Qt.Key_Down)
                go(row + 1);
            else if (event.key === Qt.Key_Up)
                go(row - 1);
            else if (event.key === Qt.Key_PageDown)
                go(row + page);
            else if (event.key === Qt.Key_PageUp)
                go(row - page);
            else if (event.key === Qt.Key_Home)
                go(0);
            else if (event.key === Qt.Key_End)
                go(count - 1);
            else if (event.key === Qt.Key_Left && open)
                sidebar.folder.setOpen(row, false);
            else if (event.key === Qt.Key_Left && sidebar.folder.parentOf(row) >= 0)
                go(sidebar.folder.parentOf(row));
            else if (event.key === Qt.Key_Right && open)
                go(row + 1);
            else if (event.key === Qt.Key_Right)
                sidebar.folder.setOpen(row, true);
            else if (event.key === Qt.Key_Space)
                sidebar.workspace.showRow(row);
            else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                event.modifiers & Qt.AltModifier ? sidebar.workspace.openRowAside(row) : sidebar.workspace.openRow(row);
            else if (event.key === Qt.Key_F2 && row >= 0 && !sidebar.folder.isFolder(row))
                sidebar.name(row, false);
            else if ((event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier)) && currentItem)
                sidebar.openMenu(row, currentItem);
            else if (event.key === Qt.Key_Escape)
                sidebar.editorWanted();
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
            required property int tab
            required property bool modified
            required property bool shown
            required property int mark
            readonly property bool current: ListView.isCurrentItem
            readonly property bool ringed: current && rows.activeFocus && Window.active
            readonly property bool names: sidebar.naming === index
            readonly property color markInk: sidebar.markColor(mark)

            width: ListView.view.width
            height: sidebar.line + (names && sidebar.namingNew ? field.height + 4 : names ? Math.max(0, field.height - 24) : 0)
            ListView.onPooled: opacity = 1
            ListView.onReused: opacity = 1

            Rectangle {
                width: parent.width
                height: sidebar.line
                radius: 8
                visible: row.shown || row.ringed || hover.hovered
                color: row.shown && !row.ringed ? Theme.accentSoft : row.ringed ? Theme.surface2 : Qt.alpha(Theme.surface2, 0.6)
                border { width: row.ringed ? 2 : 0; color: Theme.focus }
            }
            Item {
                id: words
                x: 6 + row.level * 14
                width: parent.width - x - 8
                height: sidebar.line
                Icon {
                    visible: row.folder
                    anchors.verticalCenter: parent.verticalCenter
                    width: 12; height: 12
                    name: "chevron-right"
                    color: Theme.fgMuted
                    rotation: row.open ? 90 : 0
                    Behavior on rotation { NumberAnimation { duration: Theme.quickMove; easing.type: Easing.OutCubic } }
                }
                Icon {
                    id: picture
                    x: 15
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16; height: 16
                    name: row.icon
                    thickness: 1.4
                    color: row.folder ? Theme.accentInk : row.ink >= 0 ? Theme.syntax[row.ink] : Theme.fgMuted
                }
                Text {
                    anchors { left: picture.right; leftMargin: 7; right: end.left; rightMargin: 4; verticalCenter: parent.verticalCenter }
                    visible: !row.names || sidebar.namingNew
                    elide: Text.ElideMiddle
                    text: row.name
                    color: row.mark !== FolderModel.NoMark ? row.markInk : Theme.fg
                    Behavior on color { ColorAnimation { duration: Theme.quick } }
                    opacity: row.tab === FolderModel.NoTab ? 0.85 : 1
                    font {
                        family: Theme.font; pixelSize: 13
                        weight: row.tab === FolderModel.NoTab ? Font.DemiBold : Font.Bold
                        italic: row.tab === FolderModel.PreviewTab
                    }
                    textFormat: Text.PlainText
                }
                Row {
                    id: end
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    spacing: 5
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: row.modified
                        width: 7; height: 7; radius: 3.5
                        color: Theme.accent
                    }
                    Rectangle { // a folder with changes
                        anchors.verticalCenter: parent.verticalCenter
                        visible: row.folder && row.mark !== FolderModel.NoMark
                        width: 7; height: 7; radius: 3.5
                        color: "transparent"
                        border { width: 1.5; color: row.markInk }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !row.folder && row.mark !== FolderModel.NoMark
                        text: ["", "U", "A", "M", "!"][row.mark]
                        color: row.markInk
                        font { family: Theme.font; pixelSize: 12; weight: Font.Bold }
                    }
                }
            }
            Loader {
                id: field
                active: row.names
                x: words.x + (sidebar.namingNew ? 14 : 0) + 34
                y: sidebar.namingNew ? sidebar.line + 2 : 1
                width: row.width - x - 6
                height: item ? item.implicitHeight : 0
                sourceComponent: NameField {
                    value: sidebar.namingNew ? "" : row.name
                    problem: text => sidebar.namingNew ? sidebar.folder.nameProblem(row.index, text)
                                                       : sidebar.folder.nameProblem(sidebar.folder.parentOf(row.index), text, row.index)
                    onAccepted: text => sidebar.named(row.index, text)
                    onCancelled: sidebar.named(row.index, "")
                }
            }
            HoverHandler { id: hover }
            TapHandler {
                acceptedButtons: Qt.LeftButton
                onPressedChanged: {
                    if (pressed && !row.names) {
                        rows.currentIndex = row.index;
                        rows.forceActiveFocus();
                    }
                }
                onSingleTapped: point => {
                    if (row.names)
                        return;
                    if (point.modifiers & Qt.AltModifier)
                        sidebar.workspace.openRowAside(row.index);
                    else
                        sidebar.workspace.showRow(row.index);
                }
                onDoubleTapped: if (!row.folder && !row.names) sidebar.workspace.openRow(row.index)
            }
            TapHandler {
                acceptedButtons: Qt.RightButton
                onPressedChanged: {
                    if (pressed) {
                        rows.currentIndex = row.index;
                        rows.forceActiveFocus();
                        spot.x = point.position.x;
                        sidebar.openMenu(row.index, spot);
                    }
                }
            }
            Item { id: spot; height: sidebar.line }
            Tip {
                shown: hover.hovered && !row.names
                text: row.name + ["", qsTr("\nuntracked"), qsTr("\nadded"), row.folder ? qsTr("\ncontains changes") : qsTr("\nmodified"), qsTr("\nconflict")][row.mark]
            }

            Accessible.role: Accessible.TreeItem
            Accessible.name: row.folder ? qsTr("%1, folder").arg(row.name) : row.name
            Accessible.selected: row.shown
            Accessible.focusable: true
            Accessible.focused: row.ringed
            Accessible.description: [
                row.folder ? (row.open ? qsTr("expanded") : qsTr("collapsed")) : "",
                row.level > 0 ? qsTr("level %1").arg(row.level + 1) : "",
                row.tab === FolderModel.PreviewTab ? qsTr("Preview") : row.modified ? qsTr("Open, edited") : row.tab === FolderModel.OpenTab ? qsTr("Open") : "",
                ["", qsTr("untracked"), qsTr("added"), row.folder ? qsTr("contains changes") : qsTr("modified"), qsTr("conflict")][row.mark]
            ].filter(part => part !== "").join(", ")
            Accessible.onPressAction: sidebar.workspace.showRow(row.index)
        }
    }
    ScrollThumb { list: rows }

    Accessible.role: Accessible.Tree
    Accessible.name: qsTr("Files in %1").arg(folder ? folder.name : "")
}
