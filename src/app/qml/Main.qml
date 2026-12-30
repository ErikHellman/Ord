// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

Window {
    id: root

    required property var settings
    required property string fileName
    property alias editor: editor

    readonly property bool dark: settings.dark
    readonly property color canvasColor: dark ? "#1d1a17" : "#ece6dc"
    readonly property color paperColor: dark ? "#262320" : "#fdfbf7"
    readonly property color edgeColor: dark ? "#38332e" : "#ddd5c8"
    readonly property color inkColor: dark ? "#e9e3d9" : "#2b2723"
    readonly property color quietColor: dark ? "#a1978a" : "#7c7266"
    readonly property color accentColor: dark ? "#e39a63" : "#bf5f24"
    readonly property color selectColor: dark ? "#544234" : "#f3dcc6"

    width: 960
    height: 680
    minimumWidth: 320
    minimumHeight: 200
    title: fileName + " – Ord"
    color: frame.floating ? "transparent" : canvasColor
    flags: Qt.Window | Qt.FramelessWindowHint

    // Ord has one window, so closing it also quits.
    Shortcut {
        sequences: ["Ctrl+W", "Ctrl+Q"]
        onActivated: root.close()
    }

    WindowFrame {
        id: frame
        anchors.fill: parent

        Loader {
            active: frame.shadowed
            anchors.fill: canvas
            source: active ? "Shadow.qml" : ""
            visible: !frame.tiled
            opacity: root.active ? 1 : 0.6
        }

        Rectangle {
            id: canvas
            anchors.fill: parent
            anchors.margins: frame.margin
            color: root.canvasColor
            radius: frame.shadowed && !frame.tiled ? 14 : 0

            Item {
                id: topRow
                anchors { left: parent.left; right: parent.right; top: parent.top }
                height: 40

                // The title and the buttons are weaker in an inactive window.
                readonly property real strength: root.active ? 1 : 0.5

                DragHandler {
                    target: null
                    onActiveChanged: if (active) root.startSystemMove()
                }
                TapHandler {
                    gesturePolicy: TapHandler.DragThreshold
                    onDoubleTapped: root.toggleMaximized()
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onPressedChanged: {
                        if (pressed)
                            frame.showWindowMenu(topRow.mapToItem(frame, point.position))
                    }
                }

                Text {
                    anchors.centerIn: parent
                    width: Math.min(implicitWidth, parent.width - 240)
                    elide: Text.ElideMiddle
                    text: root.fileName
                    color: root.quietColor
                    opacity: topRow.strength
                    font.pixelSize: 13
                    textFormat: Text.PlainText
                }

                component Buttons: Row {
                    property alias kinds: buttons.model
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    opacity: topRow.strength

                    Repeater {
                        id: buttons
                        WindowButton {
                            required property int modelData
                            kind: modelData
                            ink: root.quietColor
                            onClicked: root.press(kind)
                        }
                    }
                }
                Buttons {
                    anchors { left: parent.left; leftMargin: 10 }
                    kinds: frame.floating ? root.settings.leftButtons : []
                }
                Buttons {
                    anchors { right: parent.right; rightMargin: 10 }
                    kinds: frame.floating ? root.settings.rightButtons : []
                }
            }

            Rectangle {
                id: paper
                anchors {
                    left: parent.left; right: parent.right; top: topRow.bottom; bottom: parent.bottom
                    leftMargin: 10; rightMargin: 10; bottomMargin: 10
                }
                radius: 10
                color: root.paperColor
                border.color: root.edgeColor

                EditorView {
                    id: editor
                    anchors { fill: parent; leftMargin: 28; rightMargin: 8; topMargin: 14; bottomMargin: 6 }
                    focus: true
                    textColor: root.inkColor
                    caretColor: root.accentColor
                    selectionColor: root.selectColor
                }

                Text {
                    anchors.centerIn: parent
                    visible: text !== ""
                    text: editor.document ? editor.document.error : ""
                    color: root.quietColor
                    textFormat: Text.PlainText
                }
            }
        }
    }

    function press(kind: int): void {
        if (kind === WindowButton.Minimize)
            root.showMinimized();
        else if (kind === WindowButton.Maximize)
            root.toggleMaximized();
        else
            root.close();
    }

    function toggleMaximized(): void {
        if (root.visibility === Window.Maximized)
            root.showNormal();
        else
            root.showMaximized();
    }
}
