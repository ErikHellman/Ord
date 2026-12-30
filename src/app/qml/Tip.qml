// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// A tooltip below the item around it, after a moment. It is made only when it shows.
Item {
    id: tip

    property bool shown: false
    property string text

    anchors.fill: parent
    onShownChanged: {
        if (shown && text !== "") {
            wait.restart();
        } else {
            wait.stop();
            note.active = false;
        }
    }
    Timer { id: wait; interval: 700; onTriggered: note.active = true }

    Loader {
        id: note
        active: false
        sourceComponent: Rectangle {
            readonly property Item area: tip.Window.contentItem
            readonly property point place: tip.mapToItem(area, 0, tip.height + 6)

            parent: area
            x: Math.max(12, Math.min(place.x, area.width - width - 12))
            y: place.y
            z: 100
            width: words.width + 20
            height: words.height + 12
            radius: 8
            color: Theme.surface3
            Text {
                id: words
                anchors.centerIn: parent
                width: Math.min(implicitWidth, 440)
                wrapMode: Text.WrapAnywhere
                text: tip.text
                color: Theme.fg
                font { family: Theme.font; pixelSize: 12 }
                textFormat: Text.PlainText
            }
            NumberAnimation on opacity { from: 0; to: 1; duration: Theme.quick }
        }
    }
}
