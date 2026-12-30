// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// One key, as it looks on a keyboard.
Rectangle {
    property alias text: cap.text

    width: Math.max(20, cap.implicitWidth + 10)
    height: 20
    radius: 5
    color: Theme.surface
    border { color: Theme.line; width: Theme.outline }
    Text {
        id: cap
        anchors.centerIn: parent
        color: Theme.fgMuted
        font { family: Theme.font; pixelSize: 11; weight: Font.Bold }
        textFormat: Text.PlainText
    }
}
