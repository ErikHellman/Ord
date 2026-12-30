// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick

// Says a text to screen readers when it changes. It shows nothing.
Item {
    id: speaker
    property string text
    property bool urgent: false
    // Not while it is still changing, for example with each key
    property int wait: 150
    onTextChanged: text !== "" ? timer.restart() : timer.stop()
    Timer {
        id: timer
        interval: speaker.wait
        onTriggered: speaker.Accessible.announce(speaker.text, speaker.urgent ? Accessible.Assertive : Accessible.Polite)
    }
    Accessible.role: Accessible.StaticText
    Accessible.ignored: true
}
