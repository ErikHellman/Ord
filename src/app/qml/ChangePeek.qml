// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The committed lines of a change, below it. Moves with the text.
Rectangle {
    id: peek

    required property EditorView editor
    readonly property GitFile git: editor.git
    readonly property int change: editor.shownChange
    property int kind: 0 // added, changed, deleted
    property string before
    property real place: 0

    function read(): void {
        if (change < 0 || !git)
            return;
        kind = git.kindOf(change);
        before = git.before(change);
        follow();
    }
    function follow(): void {
        if (change >= 0 && git)
            place = editor.lineTop(git.lastLine(change)) + 5;
    }
    onChangeChanged: read()
    Component.onCompleted: read()
    Connections {
        target: peek.editor
        function onScrolled(): void { peek.follow() }
    }

    x: editor.textLeft
    y: place
    width: Math.min(620, editor.width - x - 12)
    height: 40 + (kind === 0 ? 0 : Math.min(old.contentHeight, 180) + 10)
    radius: 16
    color: Theme.surface2
    border { color: Theme.line; width: Theme.outline }
    clip: true
    NumberAnimation on opacity { from: 0; to: 1; duration: Theme.quick }
    readonly property color ink: [Theme.ok, Theme.accentInk, Theme.danger][kind]

    // Clicks do not go to the text below.
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; cursorShape: Qt.ArrowCursor }
    Rectangle {
        x: 6
        y: 8
        width: 3
        height: parent.height - 16
        radius: 1.5
        color: peek.ink
    }
    Text {
        x: 18
        height: 40
        verticalAlignment: Text.AlignVCenter
        text: [qsTr("Added"), qsTr("Before the change"), qsTr("Deleted")][peek.kind]
        color: Theme.fgMuted
        font { family: Theme.font; pixelSize: 12; weight: Font.Bold }
        textFormat: Text.PlainText
    }
    Row {
        anchors { right: parent.right; rightMargin: 8 }
        y: 7
        spacing: 2
        Rectangle {
            width: words.width + 22
            height: 26
            radius: 13
            color: revertTap.pressed || revertHover.hovered ? Theme.accentSoft : Theme.surface3
            Text {
                id: words
                anchors.centerIn: parent
                text: qsTr("Revert")
                color: Theme.accentInk
                font { family: Theme.font; pixelSize: 12; weight: Font.Bold }
            }
            HoverHandler { id: revertHover }
            TapHandler {
                id: revertTap
                gesturePolicy: TapHandler.ReleaseWithinBounds
                onTapped: peek.git.revert(peek.change)
            }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Revert this change")
            Accessible.onPressAction: peek.git.revert(peek.change)
        }
        IconButton {
            icon: "arrow-up"; label: qsTr("Previous change"); width: 26; height: 26
            enabled: peek.git && peek.git.count > 1
            onClicked: peek.editor.goToChange(peek.git.nextChange(peek.git.firstLine(peek.change), false))
        }
        IconButton {
            icon: "arrow-down"; label: qsTr("Next change"); width: 26; height: 26
            enabled: peek.git && peek.git.count > 1
            onClicked: peek.editor.goToChange(peek.git.nextChange(peek.git.firstLine(peek.change), true))
        }
        IconButton {
            icon: "close"; label: qsTr("Close"); width: 26; height: 26
            onClicked: peek.editor.shownChange = -1
        }
    }
    Flickable {
        visible: peek.kind !== 0
        x: 18
        y: 38
        width: parent.width - 30
        height: parent.height - 46
        contentWidth: old.width
        contentHeight: old.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        TextEdit {
            id: old
            readOnly: true
            selectByMouse: true
            activeFocusOnPress: false
            text: peek.before
            color: Theme.fg
            selectionColor: Theme.selection
            selectedTextColor: Theme.fg
            font: peek.editor.font
            textFormat: TextEdit.PlainText
        }
    }
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("The committed lines: %1").arg(before)
}
