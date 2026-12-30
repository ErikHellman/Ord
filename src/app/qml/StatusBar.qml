// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// What the text is, over the lower edge of the paper. It gets weak while the user types or
// scrolls, and comes back after a second or when the pointer is near.
Rectangle {
    id: bar

    required property EditorView editor
    property bool pointerNear: false
    property bool menuOpen: false
    required property Document document
    property bool weak: false // the keyboard is on the other side
    property real room: 0 // the largest width
    signal menuWanted(string menu, Item item)
    signal languageWanted
    signal lineWanted

    // In a narrow window the indentation goes first, then the others.
    readonly property real needed: language.width + position.width + multi.shownWidth + 8
    readonly property bool showFormat: room > needed + encoding.width + ending.width
    readonly property bool showIndentation: room > needed + encoding.width + ending.width + indentation.width

    visible: document !== null && document.loaded
    width: row.width + 8
    height: 28
    radius: 14
    color: Theme.surface2
    border { color: Theme.line; width: Theme.outline }
    opacity: !Theme.highContrast && ((resting && Theme.moves) || weak) && !pointerNear && !menuOpen ? 0.35 : 1

    property bool resting: false
    Behavior on opacity { NumberAnimation { duration: bar.resting ? Theme.medium : Theme.quick } }
    Behavior on width { NumberAnimation { duration: Theme.quickMove; easing.type: Easing.OutCubic } }

    function rest(): void {
        resting = true;
        wake.restart();
    }
    Timer { id: wake; interval: 1000; onTriggered: bar.resting = false }
    Connections {
        target: bar.editor
        function onTextInput(): void { bar.rest(); }
        function onScrolledByUser(): void { bar.rest(); }
    }

    TextMetrics {
        id: widest
        font { family: Theme.font; pixelSize: 12; weight: Font.DemiBold }
        text: qsTr("Ln %1, Sel %2").arg("88").arg("888")
    }

    Row {
        id: row
        x: 4
        anchors.verticalCenter: parent.verticalCenter

        StatusItem {
            id: language
            text: bar.document ? bar.document.languageName : ""
            name: qsTr("Language")
            pill: true
            onClicked: bar.languageWanted()
        }
        StatusItem {
            id: position
            text: bar.editor.place
            name: qsTr("Go to line")
            roomFor: widest.width + 4
            onClicked: bar.lineWanted()
        }
        StatusItem {
            id: multi
            readonly property real shownWidth: visible ? width : 0
            visible: bar.editor.caretCount > 1 || bar.editor.multiLine
            text: bar.editor.caretCount > 1 ? qsTr("Multi-line · %1 lines").arg(bar.editor.caretCount)
                                            : qsTr("Multi-line")
            name: qsTr("Back to one caret")
            pill: true
            onClicked: bar.editor.setMultiLine(false)
        }
        StatusItem {
            id: indentation
            visible: bar.showIndentation
            text: bar.document ? bar.document.indentationName : ""
            name: qsTr("Indentation")
            opens: true
            onClicked: bar.menuWanted("indentation", indentation)
        }
        StatusItem {
            id: encoding
            visible: bar.showFormat
            text: bar.document ? bar.document.encodingName : ""
            name: qsTr("Encoding")
            opens: true
            onClicked: bar.menuWanted("encoding", encoding)
        }
        StatusItem {
            id: ending
            visible: bar.showFormat
            text: bar.document ? bar.document.lineEndingName : ""
            name: qsTr("Line endings")
            opens: true
            onClicked: bar.menuWanted("line-ending", ending)
        }
    }
}
