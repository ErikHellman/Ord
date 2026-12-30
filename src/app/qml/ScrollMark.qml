// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// A thin scroll bar that shows while the text moves or the pointer is near.
Item {
    id: bar

    required property var editor // or another view with these properties
    readonly property real part: Math.min(1, editor.visiblePart)
    width: 12
    visible: part < 1

    Rectangle {
        id: mark
        anchors.right: parent.right
        width: hover.hovered || drag.active ? 8 : 5
        height: Math.max(36, bar.height * bar.part)
        y: (bar.height - height) * Math.min(1, bar.editor.scrollPosition / Math.max(0.0001, 1 - bar.part))
        radius: width / 2
        color: Theme.fgMuted
        opacity: hover.hovered || drag.active ? 0.6 : recent.running ? 0.4 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.medium } }
        Behavior on width { NumberAnimation { duration: Theme.quickMove } }
    }
    Timer { id: recent; interval: 900 }
    Connections {
        target: bar.editor
        function onScrolled(): void { recent.restart(); }
    }
    HoverHandler { id: hover }
    DragHandler {
        id: drag
        target: null
        property real start: 0
        onActiveChanged: start = bar.editor.scrollPosition
        onActiveTranslationChanged: {
            if (active)
                bar.editor.scrollToPart(start + activeTranslation.y / Math.max(1, bar.height - mark.height) * (1 - bar.part));
        }
    }
    TapHandler {
        onTapped: point => bar.editor.scrollToPart(point.position.y / bar.height - bar.part / 2)
    }
}
