// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// Where the user types the name of a file. Shows why a name cannot be used.
Item {
    id: name

    property string value
    property var problem: text => "" // of this name
    readonly property string reason: input.text === value ? "" : problem(input.text)
    property bool refused: false // the user pressed Return with a wrong name
    property bool ended: false
    signal accepted(string text)
    signal cancelled

    implicitHeight: 24 + (words.visible ? words.height + 4 : 0)

    function end(text: string, ok: bool): void {
        if (ended)
            return;
        ended = true;
        if (ok)
            accepted(text);
        else
            cancelled();
    }
    Component.onCompleted: {
        input.text = value;
        input.forceActiveFocus();
        const dot = value.lastIndexOf(".");
        input.select(0, dot > 0 ? dot : value.length);
    }

    Rectangle {
        id: well
        width: parent.width
        height: 24
        radius: 8
        color: Theme.surface
        readonly property bool wrong: name.reason !== "" && (input.text !== "" || name.refused)
        border { color: wrong ? Theme.danger : Theme.focus; width: 2 }
        TextInput {
            id: input
            anchors { fill: parent; leftMargin: 7; rightMargin: 7 }
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            color: Theme.fg
            selectionColor: Theme.selection
            selectedTextColor: Theme.fg
            selectByMouse: true
            font { family: Theme.font; pixelSize: 13; weight: Font.DemiBold }
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    if (name.reason === "")
                        name.end(text, text !== name.value);
                    else
                        name.refused = true;
                } else if (event.key === Qt.Key_Escape) {
                    name.end("", false);
                } else {
                    event.accepted = false;
                    return;
                }
                event.accepted = true;
            }
            onActiveFocusChanged: if (!activeFocus) name.end("", false)
            cursorDelegate: Rectangle { width: 2; color: Theme.focus; visible: input.activeFocus }
            Accessible.name: qsTr("Name")
            Accessible.description: words.text
        }
    }
    Text {
        id: words
        visible: well.wrong
        anchors { top: well.bottom; topMargin: 2; left: parent.left; leftMargin: 7; right: parent.right }
        wrapMode: Text.Wrap
        text: name.reason
        color: Theme.danger
        font { family: Theme.font; pixelSize: 12; weight: Font.DemiBold }
        textFormat: Text.PlainText
    }
}
