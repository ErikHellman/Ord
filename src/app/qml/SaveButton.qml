// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// A quiet circle, and an amber "Save" while there are unsaved changes.
Rectangle {
    id: button

    required property Document document
    readonly property bool unsaved: document ? document.modified && !busy : false
    // Only for a save that takes some time
    property bool busy: false
    property bool justSaved: false
    signal clicked

    width: unsaved || justSaved ? words.implicitWidth + 46 : 30
    height: 30
    radius: 15
    color: justSaved ? Theme.ok : unsaved ? Theme.accent : hover.hovered ? Theme.surface3 : Theme.surface2
    scale: tap.pressed ? 0.96 : 1
    clip: true
    Behavior on width { enabled: Theme.moves; SpringAnimation { spring: 5; damping: 0.42; epsilon: 0.3 } }
    Behavior on color { ColorAnimation { duration: Theme.quick } }
    Behavior on scale { NumberAnimation { duration: Theme.quickMove } }

    readonly property color ink: justSaved ? Theme.surface : unsaved ? Theme.accentFg : Theme.fgMuted

    Icon {
        id: icon
        x: button.unsaved || button.justSaved ? 12 : 7
        anchors.verticalCenter: parent.verticalCenter
        name: button.busy ? "spinner" : button.justSaved ? "check" : "save"
        RotationAnimator on rotation {
            running: button.busy && Theme.moves
            from: 0; to: 360; duration: 900; loops: Animation.Infinite
            onStopped: icon.rotation = 0
        }
        color: button.ink
        Behavior on x { NumberAnimation { duration: Theme.quickMove } }
    }
    Text {
        id: words
        anchors { left: icon.right; leftMargin: 6; verticalCenter: parent.verticalCenter }
        text: button.justSaved ? qsTr("Saved") : qsTr("Save")
        color: button.ink
        opacity: button.unsaved || button.justSaved ? 1 : 0
        font { family: Theme.font; pixelSize: 13; weight: Font.Bold }
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
    }

    Connections {
        target: button.document
        function onSaved(): void {
            if (!button.unsaved) {
                button.justSaved = true;
                rest.restart();
            }
        }
        function onModifiedChanged(): void {
            if (button.unsaved)
                button.justSaved = false;
        }
    }
    onDocumentChanged: justSaved = false
    Timer {
        interval: 200
        running: button.document ? button.document.saving : false
        onTriggered: button.busy = true
        onRunningChanged: if (!button.document || !button.document.saving) button.busy = false
    }
    Timer { id: rest; interval: 1500; onTriggered: button.justSaved = false }

    HoverHandler { id: hover }
    TapHandler {
        id: tap
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: button.clicked()
    }
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Save")
    Accessible.description: busy ? qsTr("Saving") : justSaved ? qsTr("Saved") : unsaved ? qsTr("Unsaved changes") : qsTr("No unsaved changes")
    Accessible.onPressAction: clicked()
}
