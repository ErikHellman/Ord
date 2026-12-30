// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// Says at the top of a page that something is missing. It stays, because the user cannot see that.
Rectangle {
    id: notice

    property alias text: words.text
    anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 10 }
    width: Math.min(words.implicitWidth + 24, parent.width - 24)
    height: 30
    radius: 10
    visible: text !== ""
    color: Theme.surface2
    border { color: Theme.line; width: Theme.outline }
    Text {
        id: words
        anchors { fill: parent; leftMargin: 12; rightMargin: 12 }
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        color: Theme.fg
        font { family: Theme.font; pixelSize: 13 }
        textFormat: Text.PlainText
    }
    Accessible.role: Accessible.AlertMessage
    Accessible.name: text
}
