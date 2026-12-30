// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The gap between two panels. A drag moves it.
Item {
    id: grip

    property string label
    property real value // for screen readers
    signal moved(real by) // from the place where the drag began
    signal started
    signal reset
    signal stepped(int by)

    width: 10

    Rectangle {
        anchors.centerIn: parent
        width: 4
        height: 36
        radius: 2
        color: Theme.fgMuted
        opacity: drag.active ? 1 : hover.hovered ? 0.6 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
    }
    HoverHandler { id: hover; cursorShape: Qt.SplitHCursor }
    DragHandler {
        id: drag
        target: null
        xAxis.enabled: true
        yAxis.enabled: false
        cursorShape: Qt.SplitHCursor
        dragThreshold: 0
        property real begin
        // The gap moves with the pointer, so the place in the window counts.
        onActiveChanged: {
            begin = centroid.scenePressPosition.x;
            if (active)
                grip.started();
        }
        onCentroidChanged: if (active) grip.moved(centroid.scenePosition.x - begin)
    }
    TapHandler { onDoubleTapped: grip.reset() }

    Accessible.role: Accessible.Slider
    Accessible.name: label
    Accessible.description: Math.round(value)
    Accessible.onIncreaseAction: stepped(1)
    Accessible.onDecreaseAction: stepped(-1)
}
