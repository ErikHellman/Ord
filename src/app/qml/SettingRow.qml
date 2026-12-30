// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// A name, what it does, and the control at the end
Item {
    id: row

    property string title
    property string note
    default property alias control: place.data

    width: parent ? parent.width : 0
    height: Math.max(words.height, place.childrenRect.height) + 20

    Column {
        id: words
        anchors { left: parent.left; right: place.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
        spacing: 2
        Text {
            width: parent.width
            text: row.title
            color: Theme.fg
            elide: Text.ElideRight
            font { family: Theme.font; pixelSize: 14; weight: Font.Bold }
            textFormat: Text.PlainText
        }
        Text {
            width: parent.width
            visible: text !== ""
            text: row.note
            color: Theme.fgMuted
            wrapMode: Text.Wrap
            font { family: Theme.font; pixelSize: 12 }
            textFormat: Text.PlainText
        }
    }
    Item {
        id: place
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        width: childrenRect.width
        height: childrenRect.height
    }
}
