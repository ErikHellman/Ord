// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

Window {
    id: root

    required property var desktop
    required property var program
    readonly property Help help: program.help

    width: 900 + 2 * frame.margin
    height: 660 + 2 * frame.margin
    minimumWidth: 560 + 2 * frame.margin
    minimumHeight: 320 + 2 * frame.margin
    title: qsTr("Help") + " – Ord"
    color: frame.floating ? "transparent" : Theme.canvas
    flags: frame.system ? Qt.Window : Qt.Window | Qt.FramelessWindowHint

    function leave(): void {
        if (field.text === "") {
            root.close();
            return;
        }
        field.text = "";
        help.query = "";
        field.input.forceActiveFocus();
    }
    Component.onCompleted: field.input.forceActiveFocus()
    Shortcut { sequences: ["Escape"]; onActivated: root.leave() }
    Shortcut { sequences: ["Ctrl+W"]; onActivated: root.close() }
    Shortcut { sequences: ["Ctrl+F"]; onActivated: { field.input.forceActiveFocus(); field.input.selectAll(); } }

    WindowFrame {
        id: frame
        anchors.fill: parent

        WindowShadow {
            anchors.fill: canvas
            visible: frame.shadowed && !frame.tiled
            opacity: root.active ? 1 : 0.6
        }
        Rectangle {
            id: canvas
            anchors { fill: parent; margins: frame.margin }
            color: Theme.canvas
            radius: frame.shadowed && !frame.tiled ? 14 : 0

            Item {
                id: top
                anchors { left: parent.left; right: parent.right; top: parent.top }
                height: 48
                DragHandler { target: null; onActiveChanged: if (active) root.startSystemMove() }
                Text {
                    anchors.centerIn: parent
                    text: qsTr("Help")
                    color: Theme.fg
                    opacity: root.active ? 1 : 0.5
                    font { family: Theme.font; pixelSize: 15; weight: Font.ExtraBold }
                    textFormat: Text.PlainText
                }
                WindowButton {
                    readonly property bool atLeft: root.desktop.leftButtons.includes(WindowButton.Close)
                    visible: frame.floating
                    anchors { verticalCenter: parent.verticalCenter; left: atLeft ? parent.left : undefined
                              right: atLeft ? undefined : parent.right; margins: 10 }
                    kind: WindowButton.Close
                    ink: Theme.fgMuted
                    onClicked: root.close()
                }
            }
            Field {
                id: field
                anchors { left: parent.left; top: top.bottom; leftMargin: 12 }
                width: 258
                height: 32
                hint: qsTr("What do you want to do?")
                onEdited: root.help.query = text
                onStepped: down => root.help.step(down)
                onSubmitted: view.forceActiveFocus()
            }
            Text {
                id: nearest
                anchors { left: field.left; right: field.right; top: field.bottom; topMargin: 8 }
                visible: root.help.nearest
                height: visible ? contentHeight + 4 : 0
                leftPadding: 10
                wrapMode: Text.Wrap
                text: qsTr("No article is a good match. These are the nearest.")
                color: Theme.fgMuted
                font { family: Theme.font; pixelSize: 12 }
                textFormat: Text.PlainText
                Speaker { text: nearest.visible ? nearest.text : "" }
            }
            ListView {
                id: list
                anchors { left: field.left; right: field.right; top: nearest.bottom; bottom: parent.bottom; topMargin: 4; bottomMargin: 12 }
                model: root.help
                currentIndex: root.help.current
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                highlightMoveDuration: 0
                onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Articles")

                section.property: "section"
                section.delegate: Item {
                    id: heading
                    required property string section
                    width: ListView.view.width
                    height: section === "" ? 0 : 30
                    Text {
                        anchors { left: parent.left; leftMargin: 10; bottom: parent.bottom; bottomMargin: 4 }
                        visible: heading.section !== ""
                        text: heading.section
                        color: Theme.fgMuted
                        font { family: Theme.font; pixelSize: 11; weight: Font.ExtraBold; capitalization: Font.AllUppercase; letterSpacing: 0.7 }
                        textFormat: Text.PlainText
                    }
                }
                delegate: Rectangle {
                    id: row
                    required property int index
                    required property string title
                    readonly property bool selected: root.help.current === index
                    width: ListView.view.width
                    height: 30
                    radius: 8
                    color: selected ? Theme.accentSoft : over.hovered ? Theme.surface2 : "transparent"
                    border { width: selected ? Theme.outline : 0; color: Theme.accent }
                    Text {
                        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; leftMargin: 10; rightMargin: 8 }
                        elide: Text.ElideRight
                        text: row.title
                        color: row.selected ? Theme.accentInk : Theme.fg
                        font { family: Theme.font; pixelSize: 13; weight: row.selected ? Font.Bold : Font.DemiBold }
                        textFormat: Text.PlainText
                    }
                    HoverHandler { id: over }
                    TapHandler { onTapped: { root.help.current = row.index; view.forceActiveFocus(); } }
                    Accessible.role: Accessible.ListItem
                    Accessible.name: row.title
                    Accessible.selectable: true
                    Accessible.selected: row.selected
                    Accessible.onPressAction: root.help.current = row.index
                }
            }
            Speaker { text: field.input.activeFocus ? root.help.title : "" }

            Rectangle {
                id: paper
                anchors { left: field.right; right: parent.right; top: top.bottom; bottom: parent.bottom; leftMargin: 12; rightMargin: 10; bottomMargin: 10 }
                radius: 22
                color: Theme.surface
                border { color: view.activeFocus ? Theme.focus : Theme.line; width: Theme.outline }

                PageView {
                    id: view
                    anchors { fill: parent; margins: 2; bottomMargin: actions.visible ? 58 : 2 }
                    clip: true
                    activeFocusOnTab: true
                    page: root.help.page
                    textSize: 15 * Settings.zoom
                    codeFont: Settings.fontFamily
                    codeSize: 13 * Settings.zoom
                    Accessible.role: Accessible.Document
                    Accessible.name: root.help.title
                }
                ScrollMark {
                    anchors { right: parent.right; rightMargin: 3; top: parent.top; topMargin: 18; bottom: view.bottom; bottomMargin: 8 }
                    editor: view
                }
                Flow {
                    id: actions
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 24; rightMargin: 24; bottomMargin: 14 }
                    visible: buttons.count > 0
                    spacing: 8
                    Repeater {
                        id: buttons
                        model: root.help.buttons
                        PushButton {
                            required property int index
                            required property string modelData
                            main: index === 0
                            text: modelData
                            onClicked: root.help.runButton(index)
                        }
                    }
                }
            }
        }
    }
}
