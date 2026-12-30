// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// Shows the question of the window over everything else. Return presses the first button, and
// Escape the last one.
Rectangle {
    id: sheet

    required property Workspace workspace
    readonly property bool asks: workspace.question.title !== undefined
    signal done

    color: Qt.alpha(Theme.canvas, 0.6)
    opacity: asks ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Theme.quick } }
    onAsksChanged: {
        if (!asks)
            done();
    }

    MouseArea { anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.AllButtons; onWheel: event => event.accepted = true }

    Loader {
        id: loader
        anchors.centerIn: parent
        // Keeps its content while it fades away.
        property var question: ({})
        Connections {
            target: sheet.workspace
            function onQuestionChanged(): void {
                if (sheet.asks) {
                    loader.active = false;
                    loader.question = sheet.workspace.question;
                    loader.active = true;
                }
            }
        }
        active: false
        sourceComponent: card
    }

    Component {
        id: card

        Rectangle {
            id: box

            property int chosen: 0
            readonly property var buttons: loader.question.buttons

            function answer(button: int): void {
                sheet.workspace.answer(button, field.text);
            }

            width: Math.min(420, sheet.width - 40)
            height: column.height + 44
            radius: 20
            color: Theme.surface
            border.color: Theme.line
            focus: true
            Component.onCompleted: {
                if (loader.question.input) {
                    field.forceActiveFocus();
                    field.cursorPosition = field.text.length;
                } else {
                    forceActiveFocus();
                }
                appear.start();
            }
            NumberAnimation { id: appear; target: box; property: "scale"; from: 0.94; to: 1; duration: Theme.medium; easing.type: Easing.OutBack }

            Keys.onReturnPressed: answer(chosen)
            Keys.onEnterPressed: answer(chosen)
            Keys.onSpacePressed: answer(chosen)
            Keys.onEscapePressed: answer(buttons.length - 1)
            Keys.onTabPressed: chosen = (chosen + 1) % buttons.length
            Keys.onBacktabPressed: chosen = (chosen + buttons.length - 1) % buttons.length
            Keys.onLeftPressed: chosen = Math.min(buttons.length - 1, chosen + 1)
            Keys.onRightPressed: chosen = Math.max(0, chosen - 1)

            Accessible.role: Accessible.AlertMessage
            Accessible.name: loader.question.title
            Accessible.description: loader.question.text

            Column {
                id: column
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: 22 }
                spacing: 10

                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: loader.question.title
                    color: Theme.fg
                    font { family: Theme.font; pixelSize: 17; weight: Font.ExtraBold }
                    textFormat: Text.PlainText
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: loader.question.text
                    color: Theme.fgMuted
                    font { family: Theme.font; pixelSize: 14 }
                    textFormat: Text.PlainText
                }
                Rectangle {
                    visible: loader.question.input
                    width: parent.width
                    height: 34
                    radius: 12
                    color: Theme.surface2
                    border { color: field.activeFocus ? Theme.focus : Theme.line; width: field.activeFocus ? 2 : 1 }
                    TextInput {
                        id: field
                        anchors { fill: parent; leftMargin: 12; rightMargin: 12 }
                        verticalAlignment: TextInput.AlignVCenter
                        clip: true
                        text: loader.question.value
                        color: Theme.fg
                        selectionColor: Theme.selection
                        selectedTextColor: Theme.fg
                        font { family: Theme.font; pixelSize: 14 }
                        Keys.onReturnPressed: box.answer(0)
                        Keys.onEscapePressed: box.answer(box.buttons.length - 1)
                    }
                }
                Item { width: 1; height: 4 }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    layoutDirection: Qt.RightToLeft

                    Repeater {
                        model: box.buttons
                        Rectangle {
                            id: choice
                            required property int index
                            required property string modelData
                            readonly property bool main: index === 0
                            width: caption.implicitWidth + 32
                            height: 32
                            radius: 16
                            color: main ? Theme.accent : press.pressed || over.hovered ? Theme.surface3 : Theme.surface2
                            border { width: box.chosen === index ? 2 : 0; color: Theme.focus }
                            scale: press.pressed ? 0.96 : 1
                            Behavior on scale { NumberAnimation { duration: Theme.quick } }
                            Text {
                                id: caption
                                anchors.centerIn: parent
                                text: choice.modelData
                                color: choice.main ? Theme.accentFg : Theme.fg
                                font { family: Theme.font; pixelSize: 13; weight: Font.Bold }
                                textFormat: Text.PlainText
                            }
                            HoverHandler { id: over }
                            TapHandler { id: press; onTapped: box.answer(choice.index) }
                            Accessible.role: Accessible.Button
                            Accessible.name: choice.modelData
                            Accessible.onPressAction: box.answer(choice.index)
                        }
                    }
                }
            }
        }
    }
}
