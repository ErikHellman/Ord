// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// Plays and pauses, and goes to a place. Times are in ms.
Rectangle {
    id: bar

    property bool playing: false
    property real duration: 0
    property real position: 0
    property bool canSeek: true
    property bool canMute: false
    property bool muted: false
    signal toggled
    signal moved(real position)
    signal muteToggled

    function time(ms: real): string {
        const all = Math.max(0, Math.round(ms / 1000));
        const two = part => String(part).padStart(2, "0");
        const hours = Math.floor(all / 3600);
        const minutes = Math.floor(all / 60) % 60;
        return hours > 0 ? hours + ":" + two(minutes) + ":" + two(all % 60) : minutes + ":" + two(all % 60);
    }
    function step(ms: real): void {
        if (canSeek)
            moved(Math.max(0, Math.min(duration, position + ms)));
    }
    // For the page: true if it was a key for this bar
    function key(event): bool {
        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
            return false;
        if (event.key === Qt.Key_Space)
            toggled();
        else if (event.key === Qt.Key_Left)
            step(-5000);
        else if (event.key === Qt.Key_Right)
            step(5000);
        else if (event.key === Qt.Key_Home)
            step(-duration);
        else if (event.key === Qt.Key_M && canMute)
            muteToggled();
        else
            return false;
        return true;
    }

    height: 44
    radius: 14
    color: Theme.surface2
    border { color: Theme.line; width: Theme.outline }

    IconButton {
        id: play
        x: 7
        anchors.verticalCenter: parent.verticalCenter
        width: 30
        height: 30
        radius: 10
        icon: bar.playing ? "pause" : "play"
        label: bar.playing ? qsTr("Pause (Space)") : qsTr("Play (Space)")
        onClicked: bar.toggled()
    }
    component Time: Text {
        anchors.verticalCenter: parent.verticalCenter
        color: Theme.fgMuted
        font { family: Theme.font; pixelSize: 12; weight: Font.DemiBold; features: { "tnum": 1 } }
        textFormat: Text.PlainText
    }
    Time {
        id: now
        anchors { left: play.right; leftMargin: 8 }
        width: end.width
        horizontalAlignment: Text.AlignRight
        text: bar.time(track.drag >= 0 ? track.drag * bar.duration : bar.position)
    }
    Item {
        id: track
        property real drag: -1 // the part where the pointer holds the knob
        // For screen readers, in seconds
        readonly property int value: Math.round(bar.position / 1000)
        readonly property int minimumValue: 0
        readonly property int maximumValue: Math.round(bar.duration / 1000)
        readonly property real part: drag >= 0 ? drag : bar.duration > 0 ? Math.min(1, bar.position / bar.duration) : 0
        anchors { left: now.right; leftMargin: 12; right: end.left; rightMargin: 12; top: parent.top; bottom: parent.bottom }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: 4
            radius: 2
            color: Theme.surface3
            Rectangle { width: parent.width * track.part; height: 4; radius: 2; color: Theme.accent }
        }
        Rectangle {
            x: (track.width - width) * track.part
            anchors.verticalCenter: parent.verticalCenter
            width: 14
            height: 14
            radius: 7
            color: Theme.accent
            visible: bar.canSeek
            scale: hold.pressed ? 1.2 : 1
            Behavior on scale { NumberAnimation { duration: Theme.quickMove } }
        }
        MouseArea {
            id: hold
            anchors.fill: parent
            enabled: bar.canSeek && bar.duration > 0
            preventStealing: true
            function partAt(x: real): real { return Math.max(0, Math.min(1, (x - 7) / Math.max(1, width - 14))); }
            onPressed: mouse => track.drag = partAt(mouse.x)
            onPositionChanged: mouse => track.drag = partAt(mouse.x)
            onReleased: { bar.moved(track.drag * bar.duration); track.drag = -1; }
            onCanceled: track.drag = -1
        }
        Accessible.role: Accessible.Slider
        Accessible.name: qsTr("Position") + ", " + now.text
        Accessible.onIncreaseAction: bar.step(5000)
        Accessible.onDecreaseAction: bar.step(-5000)
    }
    Time {
        id: end
        anchors { right: parent.right; rightMargin: bar.canMute ? 46 : 16 }
        text: bar.time(bar.duration)
    }
    IconButton {
        visible: bar.canMute
        anchors { right: parent.right; rightMargin: 7; verticalCenter: parent.verticalCenter }
        width: 30
        height: 30
        radius: 10
        icon: bar.muted ? "sound-off" : "sound"
        label: bar.muted ? qsTr("Sound On (M)") : qsTr("Sound Off (M)")
        onClicked: bar.muteToggled()
    }
}
