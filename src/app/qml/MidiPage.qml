// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The facts of a MIDI file, and a bar that plays it, in place of the editor.
FocusScope {
    id: page

    required property Pane pane
    required property Document document
    required property MidiViewer file

    function takeFocus(): void {
        forceActiveFocus();
    }
    Keys.onPressed: event => {
        const steps = new Map([[Qt.Key_Down, 40], [Qt.Key_Up, -40], [Qt.Key_PageDown, view.height * 0.9], [Qt.Key_PageUp, -view.height * 0.9]]);
        if (steps.has(event.key)) {
            view.contentY = Math.max(0, Math.min(Math.max(0, view.contentHeight - view.height), view.contentY + steps.get(event.key)));
            event.accepted = true;
        } else {
            event.accepted = bar.key(event);
        }
    }

    Flickable {
        id: view
        anchors { fill: parent; margins: 2; bottomMargin: 100 }
        clip: true
        contentHeight: all.height + 40
        boundsBehavior: Flickable.StopAtBounds
        opacity: page.file.duration > 0 || page.file.facts.length > 0 ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        Column {
            id: all
            x: (view.width - width) / 2
            y: page.file.trouble !== "" ? 54 : 34
            width: Math.min(620 * Settings.zoom, view.width - 48)
            spacing: 12
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: page.file.title
                color: Theme.fg
                font { family: Theme.font; pixelSize: 24 * Settings.zoom; weight: Font.Bold }
                textFormat: Text.PlainText
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            FactsTable { width: parent.width; facts: page.file.facts }
        }
    }
    ScrollThumb { list: view }
    PanelNotice { text: page.file.trouble }
    PlayBar {
        id: bar
        anchors { bottom: parent.bottom; bottomMargin: 46; horizontalCenter: parent.horizontalCenter }
        width: Math.min(560, parent.width - 28)
        playing: page.file.playing
        duration: page.file.duration
        position: page.file.position
        onToggled: page.file.toggle()
        onMoved: to => page.file.seek(to)
    }
    PageBar {
        pane: page.pane
        StatusItem { text: qsTr("MIDI"); name: qsTr("Format"); pill: true }
        StatusItem { text: qsTr("Read-only"); name: qsTr("State") }
    }
}
