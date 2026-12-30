// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// What a certificate or a provisioning profile says, in place of the editor.
FocusScope {
    id: page

    required property Pane pane
    required property Document document
    required property CertificateViewer file

    function takeFocus(): void {
        view.forceActiveFocus();
    }

    Flickable {
        id: view
        anchors { fill: parent; margins: 2 }
        focus: true
        clip: true
        contentHeight: all.height + 90
        boundsBehavior: Flickable.StopAtBounds
        onContentYChanged: if (moving) bar.rest()
        opacity: page.file.title !== "" ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        function move(to: real): void {
            contentY = Math.max(0, Math.min(Math.max(0, contentHeight - height), to));
        }
        Keys.onPressed: event => {
            const steps = new Map([
                [Qt.Key_Down, contentY + 40], [Qt.Key_Up, contentY - 40], [Qt.Key_PageDown, contentY + height * 0.9],
                [Qt.Key_Space, contentY + height * 0.9], [Qt.Key_PageUp, contentY - height * 0.9],
                [Qt.Key_Home, 0], [Qt.Key_End, contentHeight]
            ]);
            if (!steps.has(event.key))
                return;
            move(steps.get(event.key));
            event.accepted = true;
        }
        Column {
            id: all
            x: (view.width - width) / 2
            y: 34
            width: Math.min(620 * Settings.zoom, view.width - 48)
            spacing: 4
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
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: page.file.subtitle
                color: Theme.fgMuted
                font { family: Theme.font; pixelSize: 14 * Settings.zoom }
                textFormat: Text.PlainText
            }
            FactsTable { width: parent.width; facts: page.file.facts }
            Text {
                topPadding: 18
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("Ord shows what this file says. It does not check whether you can trust it.")
                color: Theme.fgMuted
                font { family: Theme.font; pixelSize: 12 * Settings.zoom }
                textFormat: Text.PlainText
            }
        }
        Accessible.role: Accessible.Document
        Accessible.name: page.file.title
    }
    ScrollThumb { list: view }
    PageBar {
        id: bar
        pane: page.pane
        visible: page.file.title !== ""
        StatusItem { text: qsTr("Certificate"); name: qsTr("Format"); pill: true }
        StatusItem { text: qsTr("Read-only"); name: qsTr("State") }
    }
}
