// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// A CSV text as a table
FocusScope {
    id: page

    required property Pane pane
    required property Document document
    required property TablePreview file
    signal scrolled
    signal scrolledByUser

    function takeFocus(): void {
        view.forceActiveFocus();
    }

    TableView {
        id: view
        anchors { fill: parent; leftMargin: 7; rightMargin: 7; topMargin: notice.visible ? 48 : 8; bottomMargin: 2 }
        focus: true
        clip: true
        table: page.file
        zoom: Settings.zoom
        font { family: Settings.fontFamily; pixelSize: Settings.fontSize }
        headerFont { family: Theme.font; pixelSize: 13 * Settings.zoom; weight: Font.Bold }
        bottomInset: 44
        textColor: Theme.fg
        gutterColor: Theme.gutter
        lineColor: Theme.line
        selectionColor: Theme.selection
        weakSelectionColor: Theme.surface3
        onScrolled: page.scrolled()
        onScrolledByUser: { bar.rest(); page.scrolledByUser(); }
        onHeaderWanted: header.enter()
        onMenuWanted: at => {
            clicked.x = at.x;
            clicked.y = at.y;
            page.pane.side.activate();
            page.pane.menuWanted("preview-row", clicked);
        }
        Item { id: clicked; height: 20 }
        Speaker { text: view.spokenRow }
        Speaker { text: page.file.rowsText }
        Item {
            x: view.hiddenTextArea.x
            y: view.hiddenTextArea.y
            width: view.hiddenTextArea.width
            height: view.hiddenTextArea.height
            Tip { shown: view.hiddenText !== ""; text: view.hiddenText }
        }
        Accessible.role: Accessible.Table
        Accessible.name: qsTr("Table of %1").arg(page.document.name)
        Accessible.description: page.file.rowsText
    }
    TableHeader {
        id: header
        x: view.x
        y: view.y
        width: view.width
        view: view
        table: page.file
        visible: page.file.ready
        onRowsWanted: page.takeFocus()
        onFilterWanted: (column, opener) => page.file.openFilter(column)
    }
    Rectangle {
        id: notice
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 10 }
        width: Math.min(words.implicitWidth + 24, page.width - 24)
        height: 30
        radius: 10
        visible: page.file.notice !== ""
        color: Theme.surface2
        border { color: Theme.line; width: Theme.outline }
        Text {
            id: words
            anchors { fill: parent; leftMargin: 12; rightMargin: 12 }
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            text: page.file.notice
            color: Theme.fg
            font { family: Theme.font; pixelSize: 13 }
            textFormat: Text.PlainText
        }
        Accessible.role: Accessible.AlertMessage
        Accessible.name: page.file.notice
    }
    Column {
        anchors.centerIn: parent
        spacing: 10
        visible: page.file.noneFound
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("No rows match the filters")
            color: Theme.fgMuted
            font { family: Theme.font; pixelSize: 14 }
            textFormat: Text.PlainText
        }
        PushButton {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Clear Filters")
            onClicked: page.file.clearFilters()
        }
    }
    ScrollMark {
        anchors { right: parent.right; rightMargin: 3; top: parent.top; topMargin: view.y + view.headerHeight + 6; bottom: parent.bottom; bottomMargin: 18 }
        editor: view
    }
    PageBar {
        id: bar
        pane: page.pane
        StatusItem {
            id: separator
            text: page.file.separatorName
            name: qsTr("Separator")
            pill: true
            opens: true
            onClicked: { page.pane.side.activate(); page.pane.menuWanted("preview-separator", separator); }
        }
        StatusItem { text: page.file.rowsText; name: qsTr("Rows") }
        StatusItem {
            visible: page.file.filtered
            text: qsTr("Clear Filters")
            name: qsTr("Filters")
            onClicked: page.file.clearFilters()
        }
    }
    Loader {
        anchors.fill: parent
        active: page.file.filter !== null
        readonly property TableFilter filter: page.file.filter
        onFilterChanged: show()
        Component.onCompleted: show()
        function show(): void {
            if (filter)
                setSource("FilterPanel.qml", { filter: filter, view: view });
        }
        onLoaded: item.closed.connect(() => { page.file.closeFilter(); page.takeFocus(); })
    }
}
