// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// Floats over the top of the text. The text does not move down.
Rectangle {
    id: bar

    required property var search // Search, or LargeFind
    readonly property bool lines: bar.search.onlyMatches !== undefined // it can hide the other ones
    readonly property bool bytes: bar.search.bytes !== undefined // of the hex view
    readonly property bool words: bar.search.words !== undefined // of a PDF
    signal closed

    height: search.replaceOpen ? 74 : 40
    radius: 12
    color: Theme.surface2
    border { color: Theme.line; width: Theme.outline }
    clip: true
    Behavior on height { enabled: Theme.moves; SpringAnimation { spring: 5; damping: 0.42; epsilon: 0.3 } }

    component BarButton: IconButton {
        width: 26
        height: 26
        radius: 8
        anchors.verticalCenter: parent.verticalCenter
    }
    component WordButton: Rectangle {
        id: word
        property alias text: caption.text
        signal clicked
        width: caption.implicitWidth + 20
        height: 26
        radius: 8
        color: press.pressed || over.hovered ? Theme.surface3 : "transparent"
        anchors.verticalCenter: parent.verticalCenter
        Text {
            id: caption
            anchors.centerIn: parent
            color: Theme.fg
            font { family: Theme.font; pixelSize: 13; weight: Font.DemiBold }
        }
        HoverHandler { id: over }
        TapHandler { id: press; onTapped: word.clicked() }
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: clicked()
    }

    function takeFocus(): void {
        field.takeFocus();
    }
    function close(): void {
        closed(); // first, because this bar ends with the next line
        search.close();
    }

    Component.onCompleted: {
        takeFocus();
        appear.start();
    }
    ParallelAnimation {
        id: appear
        NumberAnimation { target: bar; property: "opacity"; from: 0; to: 1; duration: Theme.quick }
        NumberAnimation { target: bar; property: "scale"; from: 0.97; to: 1; duration: Theme.mediumMove; easing.type: Easing.OutBack }
    }
    Connections {
        target: bar.search
        function onFocusWanted(): void { bar.takeFocus(); }
    }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: event => event.accepted = true }
    Keys.onEscapePressed: close()

    Row {
        id: findRow
        x: 7
        width: parent.width - 14
        height: 40
        spacing: 4

        BarButton {
            visible: !bar.lines && !bar.bytes && !bar.words
            icon: bar.search.replaceOpen ? "chevron-down" : "chevron-right"
            label: qsTr("Replace")
            onClicked: bar.search.replaceOpen = !bar.search.replaceOpen
        }
        Field {
            id: field
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - (bar.bytes ? 5 : 6) * 30
            hint: qsTr("Find")
            endMargin: status.width + 16
            other: bar.search.replaceOpen ? replacement : null
            onEdited: bar.search.text = text
            onSubmitted: shift => shift ? bar.search.previous() : bar.search.next()
            onStepped: down => down ? bar.search.next() : bar.search.previous()

            Binding { target: field; property: "text"; value: bar.search.text }

            Speaker { text: bar.search.status; wait: 600 }
            Text {
                id: status
                anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                text: bar.search.status
                color: bar.search.failed ? Theme.danger : Theme.fgMuted
                font { family: Theme.font; pixelSize: 12 }
                textFormat: Text.PlainText
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
        }
        BarButton {
            glyph: "Aa"
            label: qsTr("Match case")
            on: bar.search.matchCase
            onClicked: bar.search.matchCase = !on
        }
        BarButton {
            visible: !bar.bytes
            glyph: ".*"
            label: qsTr("Regular expression")
            on: !bar.bytes && bar.search.regex
            onClicked: bar.search.regex = !on
        }
        BarButton {
            visible: bar.words
            glyph: "W"
            label: qsTr("Whole words")
            on: bar.words && bar.search.words
            onClicked: bar.search.words = !on
        }
        BarButton {
            visible: bar.bytes
            glyph: "FF"
            label: qsTr("Bytes in hex")
            on: bar.bytes && bar.search.bytes
            onClicked: bar.search.bytes = !on
        }
        BarButton {
            visible: bar.lines
            icon: "filter"
            label: qsTr("Only matching lines")
            on: bar.lines && bar.search.onlyMatches
            onClicked: bar.search.onlyMatches = !on
        }
        BarButton { icon: "arrow-up"; label: qsTr("Previous (Shift+Return)"); onClicked: bar.search.previous() }
        BarButton { icon: "arrow-down"; label: qsTr("Next (Return)"); onClicked: bar.search.next() }
        BarButton { icon: "close"; label: qsTr("Close (Escape)"); onClicked: bar.close() }
    }
    Row {
        x: 37
        y: 36
        width: parent.width - 44
        height: 36
        spacing: 4
        visible: bar.height > 44
        opacity: bar.search.replaceOpen ? 1 : 0

        Field {
            id: replacement
            anchors.verticalCenter: parent.verticalCenter
            width: field.width
            hint: qsTr("Replace with")
            other: field
            onEdited: bar.search.replacement = text
            onSubmitted: bar.search.replace()
            Binding { target: replacement; property: "text"; value: bar.search.replacement }
        }
        WordButton { text: qsTr("Replace"); onClicked: bar.search.replace() }
        WordButton { text: qsTr("All"); onClicked: bar.search.replaceAll() }
    }
}
