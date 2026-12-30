// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The status bar of a page that shows in place of the editor
Rectangle {
    required property Pane pane
    default property alias items: row.data
    property bool resting: false

    function rest(): void {
        resting = true;
        wake.restart();
    }
    Timer { id: wake; interval: 1000; onTriggered: parent.resting = false }

    anchors { bottom: parent.bottom; bottomMargin: 8; horizontalCenter: parent.horizontalCenter }
    width: row.width + 8
    height: 28
    radius: 14
    color: Theme.surface2
    border { color: Theme.line; width: Theme.outline }
    opacity: !Theme.highContrast && ((resting && Theme.moves) || (pane.workspace.isSplit && !pane.side.active)) && !near.hovered ? 0.35 : 1
    Behavior on opacity { NumberAnimation { duration: Theme.quick } }
    HoverHandler { id: near; margin: 40 }
    Row {
        id: row
        x: 4
        anchors.verticalCenter: parent.verticalCenter
    }
}
