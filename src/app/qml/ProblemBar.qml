// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// Says over the text why a command did nothing, and where the fault is.
Rectangle {
    id: bar

    required property Document document
    property real most: 560 // width
    signal wanted(int line, int column)
    signal closed

    width: Math.min(most, words.implicitWidth + buttons.width + 40)
    height: Math.max(42, words.height + 22)
    radius: 14
    color: Theme.surface2
    border { color: Theme.line; width: Theme.outline }

    Text {
        id: words
        anchors { left: parent.left; leftMargin: 16; right: buttons.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
        text: bar.document.problemLine > 0
            ? qsTr("%1 (line %2, column %3)").arg(bar.document.problem).arg(bar.document.problemLine).arg(bar.document.problemColumn)
            : bar.document.problem
        color: Theme.fg
        font { family: Theme.font; pixelSize: 13; weight: Font.DemiBold }
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }
    component WordButton: Rectangle {
        id: button
        property alias text: caption.text
        property bool main: false
        signal clicked
        width: caption.implicitWidth + 24
        height: 28
        radius: 14
        color: main ? Theme.accentSoft : press.pressed || over.hovered ? Theme.surface3 : "transparent"
        border { width: main && over.hovered ? 1 : 0; color: Theme.accent }
        Text {
            id: caption
            anchors.centerIn: parent
            color: button.main ? Theme.accentInk : Theme.fgMuted
            font { family: Theme.font; pixelSize: 13; weight: Font.Bold }
        }
        HoverHandler { id: over }
        TapHandler { id: press; onTapped: button.clicked() }
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: clicked()
    }
    Row {
        id: buttons
        anchors { right: parent.right; rightMargin: 7; verticalCenter: parent.verticalCenter }
        spacing: 4
        WordButton { text: qsTr("Close"); onClicked: bar.closed() }
        WordButton {
            visible: bar.document.problemLine > 0
            text: qsTr("Go There")
            main: true
            onClicked: bar.wanted(bar.document.problemLine, bar.document.problemColumn)
        }
    }
    Speaker { text: words.text; urgent: true }
    Accessible.role: Accessible.AlertMessage
    Accessible.name: words.text
    NumberAnimation on opacity { from: 0; to: 1; duration: Theme.quick }
}
