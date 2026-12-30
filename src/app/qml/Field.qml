// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// A text field: a paper well with a ring for the keyboard.
Rectangle {
    id: field

    property alias text: input.text
    property alias input: input
    property bool secret: false
    property string hint
    property string label: hint // for screen readers
    property real endMargin: 10 // free for something at the end
    property Item other: null // Tab goes there
    signal submitted(bool shift)
    signal edited
    signal stepped(bool down)

    height: 28
    radius: 8
    color: Theme.surface
    border { color: input.activeFocus ? Theme.focus : Theme.line; width: input.activeFocus ? 2 : Theme.outline }

    TextInput {
        id: input
        anchors { fill: parent; leftMargin: 10; rightMargin: field.endMargin }
        verticalAlignment: TextInput.AlignVCenter
        clip: true
        activeFocusOnTab: true
        color: Theme.fg
        selectionColor: Theme.selection
        selectedTextColor: Theme.fg
        selectByMouse: true
        echoMode: field.secret ? TextInput.Password : TextInput.Normal
        font { family: Theme.font; pixelSize: 13 }
        onTextEdited: field.edited()
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                field.submitted((event.modifiers & Qt.ShiftModifier) !== 0);
            else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down)
                field.stepped(event.key === Qt.Key_Down);
            else if ((event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab) && field.other)
                field.other.takeFocus();
            else
                return;
            event.accepted = true;
        }
        cursorDelegate: Rectangle {
            width: 2
            color: Theme.focus
            visible: input.activeFocus
        }
        Accessible.name: field.label
    }
    Text {
        anchors { fill: input }
        verticalAlignment: Text.AlignVCenter
        visible: input.text === "" && input.preeditText === ""
        text: field.hint
        color: Theme.fgMuted
        elide: Text.ElideRight
        font: input.font
        textFormat: Text.PlainText
    }
    function takeFocus(): void {
        input.forceActiveFocus();
        input.selectAll();
    }
    HoverHandler { cursorShape: Qt.IBeamCursor }
}
