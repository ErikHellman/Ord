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
    Component.onCompleted: {
        loader.take();
        ready = true;
    }

    color: Qt.alpha(Theme.canvas, 0.6)
    property bool ready: false
    opacity: asks && ready ? 1 : 0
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
            function onQuestionChanged(): void { loader.take() }
        }
        function take(): void {
            if (sheet.asks) {
                active = false;
                question = sheet.workspace.question;
                active = true;
            }
        }
        active: false
        sourceComponent: card
    }

    Component {
        id: card

        Rectangle {
            id: box

            property int chosen: loader.question.careful ? -1 : 0
            readonly property var buttons: loader.question.buttons

            function answer(button: int): void {
                if (button >= 0)
                    sheet.workspace.answer(button, field.text, keep.visible && keep.on);
            }

            width: Math.min(420, sheet.width - 40)
            height: column.height + 44
            radius: 20
            color: Theme.surface
            border { color: Theme.line; width: Theme.outline }
            focus: true
            Component.onCompleted: {
                if (loader.question.input) {
                    field.input.forceActiveFocus();
                    field.input.cursorPosition = field.text.length;
                } else {
                    forceActiveFocus();
                }
                appear.start();
            }
            NumberAnimation { id: appear; target: box; property: "scale"; from: 0.94; to: 1; duration: Theme.mediumMove; easing.type: Easing.OutBack }

            Keys.onReturnPressed: answer(chosen)
            Keys.onEnterPressed: answer(chosen)
            Keys.onSpacePressed: answer(chosen)
            Keys.onEscapePressed: answer(buttons.length - 1)
            Keys.onTabPressed: chosen = (chosen + 1) % buttons.length
            Keys.onBacktabPressed: chosen = (Math.max(chosen, 0) + buttons.length - 1) % buttons.length
            Keys.onLeftPressed: chosen = Math.min(buttons.length - 1, chosen + 1)
            Keys.onRightPressed: chosen = Math.max(0, chosen - 1)

            Accessible.role: Accessible.AlertMessage
            Accessible.name: loader.question.title
            Accessible.description: loader.question.text

            Column {
                id: column
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: 22 }
                spacing: 10

                Icon {
                    visible: loader.question.symbol !== ""
                    width: 28; height: 28
                    name: loader.question.symbol
                    color: Theme.accentInk
                }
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
                Rectangle { // a fingerprint
                    visible: loader.question.box !== ""
                    width: parent.width
                    height: fingerprint.height + 20
                    radius: 10
                    color: Theme.surface2
                    TextEdit {
                        id: fingerprint
                        x: 12
                        y: 10
                        width: parent.width - 24
                        wrapMode: TextEdit.WrapAnywhere
                        readOnly: true
                        selectByMouse: true
                        activeFocusOnPress: false
                        text: loader.question.box
                        color: Theme.fg
                        selectionColor: Theme.selection
                        selectedTextColor: Theme.fg
                        font { family: Settings.fontFamily; pixelSize: 13 }
                        textFormat: TextEdit.PlainText
                        Accessible.role: Accessible.StaticText
                        Accessible.name: text
                    }
                }
                Field {
                    id: field
                    secret: loader.question.secret
                    label: loader.question.title
                    visible: loader.question.input
                    width: parent.width
                    height: 34
                    text: loader.question.value
                    onSubmitted: box.answer(0)
                }
                Item {
                    id: keep
                    property bool on: false
                    visible: loader.question.remember
                    width: parent.width
                    height: 24
                    activeFocusOnTab: true
                    Rectangle {
                        id: tick
                        anchors.verticalCenter: parent.verticalCenter
                        width: 18; height: 18; radius: 5
                        color: keep.on ? Theme.accent : Theme.surface2
                        border { width: keep.activeFocus ? 2 : Theme.outline; color: keep.activeFocus ? Theme.focus : Theme.line }
                        Icon {
                            anchors.centerIn: parent
                            width: 14; height: 14
                            visible: keep.on
                            name: "check"
                            color: Theme.accentFg
                        }
                    }
                    Text {
                        anchors { left: tick.right; leftMargin: 8; verticalCenter: parent.verticalCenter }
                        text: qsTr("Remember in the keyring of the desktop")
                        color: Theme.fg
                        font { family: Theme.font; pixelSize: 13; weight: Font.DemiBold }
                    }
                    TapHandler { onTapped: keep.on = !keep.on }
                    Keys.onSpacePressed: keep.on = !keep.on
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: qsTr("Remember in the keyring of the desktop")
                    Accessible.checkable: true
                    Accessible.checked: on
                    Accessible.onToggleAction: on = !on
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
                            Behavior on scale { NumberAnimation { duration: Theme.quickMove } }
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
                            Accessible.focusable: true
                            Accessible.focused: box.activeFocus && box.chosen === choice.index
                            Accessible.onPressAction: box.answer(choice.index)
                        }
                    }
                }
            }
        }
    }
}
