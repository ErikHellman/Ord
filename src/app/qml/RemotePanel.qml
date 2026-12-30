// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// In the center of the paper, while the text of a file on a host is not here
FocusScope {
    id: panel

    required property Document document
    readonly property bool connecting: document.remoteState === Document.Connecting
    readonly property bool failed: document.remoteState === Document.NotLoaded
    // A fast host shows no progress.
    opacity: connecting ? 0 : 1
    onConnectingChanged: connecting ? soon.restart() : soon.stop()
    Component.onCompleted: if (connecting) soon.start()
    states: State {
        name: "slow"
        when: panel.connecting && !soon.running && soon.passed
        PropertyChanges { panel.opacity: 1 }
    }
    transitions: Transition { NumberAnimation { property: "opacity"; duration: Theme.quick } }
    Timer {
        id: soon
        property bool passed: false
        interval: 300
        onTriggered: passed = true
        onRunningChanged: if (running) passed = false
    }

    Column {
        anchors.centerIn: parent
        width: Math.min(400, panel.width - 48)
        spacing: 12

        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 40; height: 40
            name: "network"
            color: panel.failed ? Theme.danger : Theme.accentInk
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: panel.connecting ? qsTr("Connecting to %1").arg(panel.document.host)
                : panel.failed ? qsTr("“%1” could not be opened").arg(panel.document.name)
                : qsTr("Not connected to %1").arg(panel.document.host)
            color: Theme.fg
            font { family: Theme.font; pixelSize: 18; weight: Font.ExtraBold }
            textFormat: Text.PlainText
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: panel.failed ? panel.document.remoteProblem : panel.document.shownPath
            color: Theme.fgMuted
            font { family: Theme.font; pixelSize: 14 }
            textFormat: Text.PlainText
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8
            PushButton {
                visible: panel.failed && panel.document.maySudo
                focus: visible
                text: qsTr("Open with sudo")
                main: true
                onClicked: panel.document.connectWithSudo()
            }
            PushButton {
                id: action
                focus: !panel.document.maySudo
                main: !panel.connecting && !panel.document.maySudo
                text: panel.connecting ? qsTr("Cancel") : panel.failed ? qsTr("Try Again") : qsTr("Connect")
                onClicked: panel.connecting ? panel.document.cancelConnection() : panel.document.connectNow()
            }
        }
    }
}
