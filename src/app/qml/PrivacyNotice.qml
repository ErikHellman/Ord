// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtQuick.Window
import Ord

// The first time: says what Ord sends, and leads to the switches. It does not take the keyboard,
// because the user came to write something. Escape closes it when nothing else wants that key.
Rectangle {
    id: notice

    property real most: 520 // width
    signal settingsWanted
    signal finished

    width: Math.min(most, 520)
    height: words.height + buttons.height + 42
    radius: 18
    color: Theme.surface2
    border { color: Theme.line; width: Theme.outline }

    // Clicks do not go through to the text.
    MouseArea { anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.ArrowCursor }

    Column {
        id: words
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16 }
        spacing: 4
        Text {
            id: title
            width: parent.width
            text: qsTr("Ord sends crash reports and usage counts")
            color: Theme.fg
            wrapMode: Text.Wrap
            font { family: Theme.font; pixelSize: 15; weight: Font.ExtraBold }
            textFormat: Text.PlainText
        }
        Text {
            id: body
            width: parent.width
            text: qsTr("They are anonymous and help to make Ord better. They never have your text or the names of your files. Nothing was sent before this notice, and you can turn both off.")
            color: Theme.fgMuted
            wrapMode: Text.Wrap
            font { family: Theme.font; pixelSize: 13; weight: Font.DemiBold }
            textFormat: Text.PlainText
        }
    }
    Row {
        id: buttons
        anchors { right: parent.right; bottom: parent.bottom; margins: 14 }
        spacing: 8
        PushButton {
            text: qsTr("Settings…")
            onClicked: {
                notice.settingsWanted();
                Telemetry.noticeRead();
            }
        }
        PushButton {
            text: qsTr("OK")
            main: true
            onClicked: {
                notice.finished();
                Telemetry.noticeRead();
            }
        }
    }
    // A screen reader that just heard of the window would miss it.
    Speaker {
        wait: 1500
        text: notice.Window.active ? notice.Accessible.name + " " + qsTr("Escape closes this notice. The switches are in the settings.") : ""
    }
    Accessible.role: Accessible.AlertMessage
    Accessible.name: title.text + ". " + body.text
    NumberAnimation on opacity { from: 0; to: 1; duration: Theme.medium; onFinished: Telemetry.noticeShown() }
    transform: Translate { NumberAnimation on y { from: 12; to: 0; duration: Theme.mediumMove; easing.type: Easing.OutCubic } }
}
