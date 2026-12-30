// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The commit of a line, next to the column with the people. It takes no clicks.
Rectangle {
    id: card

    required property EditorView editor
    property var commit: ({})
    property real place: 0

    function read(): void {
        if (editor.cardLine >= 0 && editor.git)
            commit = editor.git.commitAt(editor.cardLine);
        follow();
    }
    function follow(): void { place = editor.lineTop(editor.cardLine) }
    Component.onCompleted: read()
    Connections {
        target: card.editor
        function onCardLineChanged(): void { card.read() }
        function onScrolled(): void { card.follow() }
    }
    Connections {
        target: card.editor.git
        function onMessageRead(): void { card.read() }
    }

    x: editor.blameWidth + 6
    y: Math.max(6, Math.min(place, editor.height - height - 6))
    width: Math.min(340, editor.width - x - 6)
    height: Math.min(content.height + 28, editor.height - 12)
    radius: 16
    color: Theme.surface
    border { color: Theme.line; width: Theme.outline }
    clip: true
    NumberAnimation on opacity { from: 0; to: 1; duration: Theme.quick }

    component Line: Text {
        width: parent.width
        visible: text !== ""
        color: Theme.fgMuted
        font { family: Theme.font; pixelSize: 12 }
        elide: Text.ElideRight
        textFormat: Text.PlainText
    }
    Column {
        id: content
        x: 14
        y: 14
        width: card.width - 28
        spacing: 3
        Line { text: card.commit.author ?? ""; color: Theme.fg; font.weight: Font.Bold; font.pixelSize: 14 }
        Line { text: card.commit.mail ?? "" }
        Line { text: card.commit.hash ? card.commit.date + " · " + card.commit.hash : "" }
        Item { width: 1; height: 5; visible: message.visible }
        Line {
            id: message
            text: card.commit.message ?? ""
            color: Theme.fg
            font.pixelSize: 13
            wrapMode: Text.Wrap
            maximumLineCount: 24
        }
    }
    Accessible.role: Accessible.ToolTip
    Accessible.name: [commit.author, commit.mail, commit.date, commit.message].join(", ")
}
