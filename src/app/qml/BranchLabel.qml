// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The git branch, and a dot for changes that are not committed. Not a button: a drag on it moves
// the window.
Item {
    id: label

    required property Repository repository
    property bool narrow: false
    readonly property string name: repository.detached ? qsTr("Detached %1").arg(repository.branch) : repository.branch

    width: content.width
    height: 28

    Row {
        id: content
        anchors.verticalCenter: parent.verticalCenter
        spacing: 5
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: "branch"
            color: Theme.fgMuted
        }
        Text {
            visible: !label.narrow
            anchors.verticalCenter: parent.verticalCenter
            // A long name loses its middle.
            text: label.name.length > 28 ? label.name.slice(0, 14) + "…" + label.name.slice(-13) : label.name
            color: Theme.fgMuted
            font { family: Theme.font; pixelSize: 13; weight: Font.DemiBold }
            textFormat: Text.PlainText
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 7
            height: 7
            radius: 3.5
            color: Theme.accentInk
            opacity: label.repository.dirty ? 1 : 0
            scale: label.repository.dirty || !Theme.moves ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.quick } }
            Behavior on scale { NumberAnimation { duration: Theme.quickMove; easing.type: Easing.OutBack } }
        }
    }
    HoverHandler { id: hover }
    readonly property string state_: repository.dirty ? qsTr("Uncommitted changes") : qsTr("No uncommitted changes")
    Tip { shown: hover.hovered; text: label.name + "\n" + label.state_ }

    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("Git branch %1, %2").arg(name).arg(state_)
}
