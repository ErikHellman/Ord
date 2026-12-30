// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The tools for the annotations of a PDF. Floats over the top of the pages, as the find bar does.
Rectangle {
    id: bar

    required property PdfMarks marks
    required property real most // wide
    readonly property bool limited: marks.reason !== ""
    signal closed
    signal copyWanted

    width: Math.min(most, (limited ? why.implicitWidth : tools.width + options.width + rows.spacing) + 14)
    height: rows.height + 14
    radius: 12
    color: Theme.surface2
    border { color: Theme.line; width: Theme.outline }
    Behavior on width { enabled: Theme.moves; NumberAnimation { duration: Theme.quickMove; easing.type: Easing.OutCubic } }

    component Tool: IconButton {
        property int kind
        width: 28
        height: 26
        radius: 8
        on: bar.marks.tool === kind
        onClicked: bar.marks.choose(kind)
        activeFocusOnTab: true
        Keys.onSpacePressed: clicked()
        Keys.onReturnPressed: clicked()
    }
    component Line: Rectangle { width: 1; height: 18; color: Theme.line; anchors.verticalCenter: parent.verticalCenter }

    Component.onCompleted: appear.start()
    ParallelAnimation {
        id: appear
        NumberAnimation { target: bar; property: "opacity"; from: 0; to: 1; duration: Theme.quick }
        NumberAnimation { target: bar; property: "scale"; from: 0.97; to: 1; duration: Theme.mediumMove; easing.type: Easing.OutBack }
    }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: event => event.accepted = true }
    Keys.onEscapePressed: closed()
    Speaker {
        text: bar.limited ? bar.marks.reason
            : bar.marks.tool === PdfMarks.Highlight ? qsTr("Highlight: drag over text")
            : bar.marks.tool === PdfMarks.Underline ? qsTr("Underline: drag over text")
            : bar.marks.tool === PdfMarks.Strikethrough ? qsTr("Strikethrough: drag over text")
            : bar.marks.tool === PdfMarks.Note ? qsTr("Note: click on a page")
            : bar.marks.tool === PdfMarks.TextBox ? qsTr("Text box: click on a page")
            : bar.marks.tool === PdfMarks.Pen ? qsTr("Pen: draw on a page")
            : bar.marks.selected || bar.marks.cardOpen || bar.marks.typing ? "" : bar.Accessible.name
    }

    Accessible.role: Accessible.ToolBar
    Accessible.name: qsTr("Annotation bar")

    Flow {
        id: rows
        x: 7
        y: 7
        width: parent.width - 14
        spacing: 4
        visible: !bar.limited

        Row {
            id: tools
            spacing: 4
            Tool { kind: PdfMarks.Highlight; icon: "highlight"; label: qsTr("Highlight") }
            Tool { kind: PdfMarks.Underline; icon: "underline"; label: qsTr("Underline") }
            Tool { kind: PdfMarks.Strikethrough; icon: "strikethrough"; label: qsTr("Strikethrough") }
            Tool { kind: PdfMarks.Note; icon: "note"; label: qsTr("Note") }
            Tool { kind: PdfMarks.TextBox; icon: "text-box"; label: qsTr("Text box") }
            Tool { kind: PdfMarks.Pen; icon: "pen"; label: qsTr("Pen") }
        }
        Row {
            id: options
            spacing: 4
            Line { opacity: options.y === 0 ? 1 : 0 } // not visible, which would change the width and so the row
            Repeater {
                model: bar.marks.colors
                Item {
                    id: dot
                    required property int index
                    required property color modelData
                    readonly property string name: [qsTr("Yellow"), qsTr("Green"), qsTr("Blue"), qsTr("Pink"), qsTr("Purple")][index]
                    readonly property bool on: bar.marks.color === index
                    width: 26
                    height: 26
                    enabled: bar.marks.canColor
                    opacity: enabled ? 1 : 0.35
                    activeFocusOnTab: true
                    Keys.onSpacePressed: bar.marks.color = index
                    Keys.onReturnPressed: bar.marks.color = index
                    Rectangle {
                        anchors.fill: parent
                        radius: 8
                        color: dot.on ? Theme.accentSoft : over.hovered ? Theme.surface3 : "transparent"
                        border { width: dot.activeFocus ? 2 : dot.on ? 1 : 0; color: dot.activeFocus ? Theme.focus : Theme.accent }
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        width: 14
                        height: 14
                        radius: 7
                        color: dot.modelData
                        border { width: 1; color: Qt.alpha(Theme.fg, 0.25) }
                    }
                    HoverHandler { id: over }
                    TapHandler { onTapped: bar.marks.color = dot.index }
                    Tip { shown: over.hovered; text: dot.name }
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: dot.name
                    Accessible.checkable: true
                    Accessible.checked: dot.on
                    Accessible.focusable: true
                    Accessible.onPressAction: bar.marks.color = dot.index
                }
            }
            Line { visible: bar.marks.sizes || bar.marks.widths }
            Row {
                visible: bar.marks.sizes
                Tool { kind: -1; on: false; glyph: "−"; label: qsTr("Smaller text"); onClicked: bar.marks.stepTextSize(-1) }
                Text {
                    width: 26
                    height: 26
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: Math.round(bar.marks.textSize)
                    color: Theme.fg
                    font { family: Theme.font; pixelSize: 13; weight: Font.DemiBold }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: qsTr("Text size %1").arg(text)
                }
                Tool { kind: -1; on: false; glyph: "+"; label: qsTr("Bigger text"); onClicked: bar.marks.stepTextSize(1) }
            }
            Repeater {
                model: bar.marks.widths ? [1.5, 3, 6] : []
                Tool {
                    id: thick
                    required property int index
                    required property real modelData
                    kind: -1
                    label: [qsTr("Thin line"), qsTr("Medium line"), qsTr("Thick line")][index]
                    on: Math.abs(bar.marks.penWidth - modelData) < 0.1
                    onClicked: bar.marks.penWidth = modelData
                    Rectangle {
                        anchors.centerIn: parent
                        width: 14
                        height: thick.modelData
                        radius: height / 2
                        color: thick.ink
                    }
                }
            }
            Line {}
            Tool {
                visible: bar.marks.canDelete
                kind: -1
                on: false
                icon: "trash"
                label: qsTr("Delete")
                onClicked: bar.marks.remove()
            }
            Tool { kind: -1; on: false; icon: "close"; label: qsTr("Close"); onClicked: bar.closed() }
        }
    }
    Row {
        id: why
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        visible: bar.limited
        spacing: 8
        Icon { anchors.verticalCenter: parent.verticalCenter; name: "lock"; color: Theme.fgMuted }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, bar.most - (copy.visible ? copy.width : 0) - 90)
            wrapMode: Text.Wrap
            text: bar.marks.reason
            color: Theme.fg
            font { family: Theme.font; pixelSize: 13 }
            textFormat: Text.PlainText
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
        PushButton {
            id: copy
            anchors.verticalCenter: parent.verticalCenter
            visible: bar.marks.isSigned
            text: qsTr("Annotate a Copy")
            onClicked: bar.copyWanted()
        }
        Tool { anchors.verticalCenter: parent.verticalCenter; kind: -1; on: false; icon: "close"; label: qsTr("Close"); onClicked: bar.closed() }
    }
    states: State {
        when: bar.limited
        PropertyChanges { bar.height: why.height + 16 }
    }
    Speaker { text: bar.marks.reason }
}
