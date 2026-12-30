// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The symbols of a program or a library, in place of the editor.
FocusScope {
    id: page

    required property Pane pane
    required property Document document
    required property ProgramViewer file
    readonly property real zoom: Settings.zoom
    readonly property SymbolModel symbols: file.model
    // From the right edge
    readonly property real sizeWidth: 86 * zoom
    readonly property real addressWidth: width > 620 ? 150 * zoom : 0
    readonly property real kindWidth: width > 460 ? 150 * zoom : 0

    function takeFocus(): void {
        rows.forceActiveFocus();
        if (rows.currentIndex < 0)
            rows.go(0, false);
    }
    Connections {
        target: page.file
        function onFilterWanted(): void { filter.takeFocus(); }
    }
    Connections {
        target: page.symbols
        function onModelReset(): void { rows.currentIndex = -1; }
    }

    Column {
        id: head
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 14; topMargin: notice.visible ? 48 : 12 }
        spacing: 8
        opacity: page.file.ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }

        Flow {
            width: parent.width
            spacing: 10
            Text {
                height: 30
                verticalAlignment: Text.AlignVCenter
                text: page.file.type
                color: Theme.fg
                font { family: Theme.font; pixelSize: 15; weight: Font.Bold }
                textFormat: Text.PlainText
            }
            Text {
                height: 30
                verticalAlignment: Text.AlignVCenter
                visible: page.file.processors.length === 1
                text: page.file.processors.join("")
                color: Theme.fgMuted
                font { family: Theme.font; pixelSize: 14; weight: Font.DemiBold }
                textFormat: Text.PlainText
            }
            Segments {
                visible: page.file.processors.length > 1
                label: qsTr("Processor")
                options: page.file.processors
                current: page.file.processor
                onChosen: index => page.file.processor = index
            }
        }
        Text {
            id: needs
            property bool all: false
            width: parent.width
            visible: page.file.libraries.length > 0
            text: qsTr("Needs %1").arg(page.file.libraries.join(", "))
            wrapMode: Text.Wrap
            maximumLineCount: all ? 8 : 1
            elide: Text.ElideRight
            color: over.hovered && (truncated || all) ? Theme.fg : Theme.fgMuted
            font { family: Theme.font; pixelSize: 13 }
            textFormat: Text.PlainText
            HoverHandler { id: over }
            TapHandler { onTapped: needs.all = !needs.all }
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
        Flow {
            width: parent.width
            spacing: 10
            Field {
                id: filter
                width: Math.min(260, parent.width)
                height: 30
                radius: 15
                hint: qsTr("Filter by name")
                other: rows
                onEdited: page.symbols.filter = text
                onSubmitted: page.takeFocus()
                onStepped: page.takeFocus()
                Keys.onEscapePressed: {
                    text = "";
                    page.symbols.filter = "";
                    page.takeFocus();
                }
            }
            Segments {
                label: qsTr("Symbols")
                options: [qsTr("All"), qsTr("Exported"), qsTr("Imported"), qsTr("Internal")]
                current: page.symbols.scope
                onChosen: index => page.symbols.scope = index
            }
        }
    }

    component HeaderCell: Item {
        id: cell
        required property int column
        required property string title
        property bool atEnd: false
        readonly property bool sorted: page.symbols.sortColumn === column
        height: parent.height
        visible: width > 0
        Rectangle {
            anchors { fill: parent; margins: 2 }
            radius: 8
            color: Theme.surface3
            opacity: tap.pressed ? 1 : hover.hovered ? 0.6 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        }
        Text {
            id: words
            x: cell.atEnd ? cell.width - width - 10 : 10
            anchors.verticalCenter: parent.verticalCenter
            text: cell.title
            color: cell.sorted ? Theme.accentInk : Theme.fg
            font { family: Theme.font; pixelSize: 13 * page.zoom; weight: Font.Bold }
            textFormat: Text.PlainText
        }
        Icon {
            visible: cell.sorted
            x: cell.atEnd ? words.x - 14 : words.x + words.width + 3
            anchors.verticalCenter: parent.verticalCenter
            width: 11; height: 11
            name: "chevron-down"
            rotation: page.symbols.descending ? 0 : 180
            color: Theme.accentInk
            Behavior on rotation { NumberAnimation { duration: Theme.quickMove; easing.type: Easing.OutCubic } }
        }
        HoverHandler { id: hover }
        TapHandler {
            id: tap
            gesturePolicy: TapHandler.ReleaseWithinBounds
            onTapped: page.symbols.sortBy(cell.column)
        }
        Accessible.role: Accessible.ColumnHeader
        Accessible.name: title
        Accessible.description: !sorted ? "" : page.symbols.descending ? qsTr("Sorted descending") : qsTr("Sorted ascending")
        Accessible.onPressAction: page.symbols.sortBy(column)
    }
    Rectangle {
        id: header
        anchors { left: parent.left; right: parent.right; top: head.bottom; topMargin: 10; leftMargin: 2; rightMargin: 2 }
        height: Math.round(30 * page.zoom)
        color: Theme.currentLine
        opacity: head.opacity
        HeaderCell { column: SymbolModel.Name; title: qsTr("Name"); x: 4; width: kinds.x - x }
        HeaderCell { id: kinds; column: SymbolModel.Kind; title: qsTr("Kind"); x: addresses.x - width; width: page.kindWidth }
        HeaderCell { id: addresses; column: SymbolModel.Address; title: qsTr("Address"); atEnd: true; x: sizes.x - width; width: page.addressWidth }
        HeaderCell { id: sizes; column: SymbolModel.Size; title: qsTr("Size"); atEnd: true; x: parent.width - width - 8; width: page.sizeWidth }
    }

    RowList {
        id: rows
        anchors { left: header.left; right: header.right; top: header.bottom; bottom: parent.bottom; bottomMargin: 2 }
        line: Math.round(26 * page.zoom)
        model: page.symbols
        opacity: head.opacity
        onScrolledByUser: bar.rest()
        onMoved: (row, extend) => page.symbols.select(row, extend, false)
        Keys.onReturnPressed: page.file.showBytes(currentIndex)
        Keys.onEnterPressed: page.file.showBytes(currentIndex)
        Keys.onTabPressed: filter.takeFocus()

        delegate: Item {
            id: row

            required property int index
            required property string name
            required property string kind
            required property string address
            required property string size
            required property bool selected
            readonly property bool ringed: ListView.isCurrentItem && rows.activeFocus

            component Cell: Text {
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.fgMuted
                elide: Text.ElideRight
                font { family: Theme.font; pixelSize: 13 * page.zoom; features: { "tnum": 1 } }
                textFormat: Text.PlainText
            }

            width: ListView.view.width
            height: rows.line
            Rectangle {
                anchors { fill: parent; leftMargin: 6; rightMargin: 6 }
                radius: 8
                visible: row.selected || row.ringed || hover.hovered
                color: row.selected ? (rows.activeFocus ? Theme.selection : Theme.surface3) : hover.hovered ? Qt.alpha(Theme.surface2, 0.6) : "transparent"
                border { width: row.ringed ? 1 : 0; color: Theme.focus }
            }
            Cell {
                x: 14
                width: kinds.x - x - 8
                text: row.name
                elide: Text.ElideMiddle
                color: Theme.fg
                font { family: Settings.fontFamily; pixelSize: Settings.fontSize }
            }
            Cell { x: kinds.x + 10; width: kinds.width - 14; visible: kinds.visible; text: row.kind }
            Cell { x: addresses.x; width: addresses.width - 10; visible: addresses.visible; horizontalAlignment: Text.AlignRight; text: row.address }
            Cell { x: sizes.x; width: sizes.width - 10; horizontalAlignment: Text.AlignRight; text: row.size }
            HoverHandler { id: hover }
            TapHandler {
                onPressedChanged: {
                    if (pressed) {
                        rows.forceActiveFocus();
                        rows.currentIndex = row.index;
                        page.symbols.select(row.index, (point.modifiers & Qt.ShiftModifier) !== 0, (point.modifiers & Qt.ControlModifier) !== 0);
                    }
                }
                onDoubleTapped: page.file.showBytes(row.index)
            }
            Accessible.role: Accessible.Row
            Accessible.name: [row.name, row.kind, row.address, row.size].filter(part => part !== "").join(", ")
            Accessible.selected: row.selected
            Accessible.focusable: true
            Accessible.focused: row.ringed
            Accessible.onPressAction: page.file.showBytes(row.index)
        }
        Accessible.role: Accessible.Table
        Accessible.name: qsTr("Symbols in %1").arg(page.document.name)
    }
    ScrollThumb { list: rows }
    Text {
        anchors { horizontalCenter: rows.horizontalCenter; top: rows.top; topMargin: Math.max(24, rows.height / 3) }
        width: Math.min(420, page.width - 48)
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        visible: page.file.ready && rows.count === 0
        text: page.symbols.scope === 3 && page.file.missing !== "" ? page.file.missing : qsTr("No symbols to show")
        color: Theme.fgMuted
        font { family: Theme.font; pixelSize: 14 }
        textFormat: Text.PlainText
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
    PanelNotice { id: notice; text: page.file.notice }
    PageBar {
        id: bar
        pane: page.pane
        visible: page.file.ready
        StatusItem { text: page.file.summary; name: qsTr("Symbols") }
        StatusItem { text: qsTr("Read-only"); name: qsTr("State") }
    }
}
