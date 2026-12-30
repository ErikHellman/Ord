// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The text of a note in a PDF, next to its sheet.
Rectangle {
    id: card

    required property PdfMarks marks
    required property rect place // of the note
    required property size room
    readonly property bool writable: marks.cardReason === ""

    function takeFocus(): void { words.forceActiveFocus(); }

    readonly property bool after: place.x + place.width + 10 + width <= room.width - 8
    x: Math.max(8, Math.min(after ? place.x + place.width + 10 : place.x - width - 10, room.width - width - 8))
    y: Math.max(8, Math.min(place.y, room.height - height - 8))
    width: Math.min(280, room.width - 16)
    height: content.height + 24
    radius: 16
    color: Theme.surface
    border { color: Theme.line; width: Theme.outline }
    NumberAnimation on opacity { from: 0; to: 1; duration: Theme.quick }

    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: event => event.accepted = true }

    component Words: Text {
        width: parent.width
        wrapMode: Text.Wrap
        color: Theme.fg
        font { family: Theme.font; pixelSize: 13 }
        textFormat: Text.PlainText
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
    Column {
        id: content
        x: 14
        y: 12
        width: card.width - 28
        spacing: 6
        Words { visible: text !== ""; text: card.marks.cardAuthor; font.weight: Font.Bold }
        Flickable {
            id: flick
            width: parent.width
            height: Math.min(contentHeight, Math.max(60, Math.min(220, card.room.height - 160)))
            contentHeight: words.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            TextEdit {
                id: words
                width: flick.width
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.PlainText
                readOnly: !card.writable
                selectByMouse: true
                color: Theme.fg
                selectionColor: Theme.selection
                selectedTextColor: Theme.fg
                font { family: Theme.font; pixelSize: 14 }
                Component.onCompleted: { text = card.marks.cardText(); cursorPosition = length; }
                onTextChanged: if (card.writable && text !== card.marks.cardText()) card.marks.writeCard(text)
                onCursorRectangleChanged: {
                    if (cursorRectangle.y < flick.contentY)
                        flick.contentY = cursorRectangle.y;
                    else if (cursorRectangle.y + cursorRectangle.height > flick.contentY + flick.height)
                        flick.contentY = cursorRectangle.y + cursorRectangle.height - flick.height;
                }
                Keys.onEscapePressed: card.marks.leave()
                Accessible.role: Accessible.EditableText
                Accessible.name: qsTr("Note")
                Text {
                    visible: words.text === "" && !words.inputMethodComposing
                    text: card.writable ? qsTr("Write a note") : qsTr("This note is empty")
                    color: Theme.fgMuted
                    font: words.font
                    textFormat: Text.PlainText
                }
            }
        }
        Repeater {
            model: card.marks.cardReplies
            Column {
                id: reply
                required property var modelData
                width: content.width
                spacing: 2
                Rectangle { width: parent.width; height: 1; color: Theme.line }
                Words { visible: text !== ""; text: reply.modelData.author; font { pixelSize: 12; weight: Font.Bold } }
                Words { text: reply.modelData.text }
            }
        }
        Words { visible: text !== ""; text: card.marks.cardReason; color: Theme.fgMuted; font.pixelSize: 12 }
    }
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Note")
}
