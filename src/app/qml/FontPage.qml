// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// A font: a sample, what it says about itself, and all its characters.
FocusScope {
    id: page

    required property Pane pane
    required property Document document
    required property FontViewer file
    readonly property real zoom: Settings.zoom
    readonly property int cell: Math.round(52 * zoom)
    readonly property int columns: Math.max(1, Math.floor(Math.min(780 * zoom, view.width - 48) / cell))
    readonly property real side: (view.width - columns * cell) / 2

    function takeFocus(): void {
        view.forceActiveFocus();
    }

    ListView {
        id: view
        anchors { fill: parent; margins: 2 }
        focus: true
        clip: true
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: false
        currentIndex: -1
        onContentYChanged: if (moving) { touched = true; bar.rest(); }
        property bool touched: false // else it stays at the top while its head gets its height
        onContentHeightChanged: if (!touched) positionViewAtBeginning()
        opacity: page.file.ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        model: Math.ceil(page.file.characters / page.columns)

        function select(place: int): void {
            touched = true;
            page.file.selected = Math.max(0, Math.min(page.file.characters - 1, place));
            const at = Math.floor(page.file.selected / page.columns);
            positionViewAtIndex(at, ListView.Contain);
            const low = (at + 1) * page.cell + 44 - height; // not below the bar
            if (contentY < low)
                contentY = low;
        }
        Keys.onPressed: event => {
            const now = page.file.selected;
            const some = page.columns * Math.max(1, Math.floor(height / page.cell) - 1);
            const steps = new Map([
                [Qt.Key_Left, now - 1], [Qt.Key_Right, now + 1], [Qt.Key_Up, now - page.columns], [Qt.Key_Down, now + page.columns],
                [Qt.Key_PageUp, now - some], [Qt.Key_PageDown, now + some], [Qt.Key_End, page.file.characters - 1]
            ]);
            if (event.key === Qt.Key_Home || (event.key === Qt.Key_Up && now < page.columns)) {
                page.file.selected = -1;
                positionViewAtBeginning();
            } else if (steps.has(event.key)) {
                select(steps.get(event.key));
            } else {
                return;
            }
            event.accepted = true;
        }

        header: Column {
            x: page.side
            width: page.columns * page.cell
            topPadding: 32
            spacing: 4
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: page.file.title
                color: Theme.fg
                font { family: Theme.font; pixelSize: 24 * page.zoom; weight: Font.Bold }
                textFormat: Text.PlainText
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: page.file.subtitle
                color: Theme.fgMuted
                font { family: Theme.font; pixelSize: 14 * page.zoom }
                textFormat: Text.PlainText
            }
            Item { width: 1; height: 10 }
            Repeater {
                model: [14, 18, 24, 36, 48, 72]
                Item {
                    id: sample
                    required property int modelData
                    width: parent.width
                    height: Math.round(modelData * 1.35 * page.zoom) + 6
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: sample.modelData
                        color: Theme.gutter
                        font { family: Theme.font; pixelSize: 11 * page.zoom; features: { "tnum": 1 } }
                    }
                    FontText {
                        x: 30 * page.zoom
                        width: view.width - page.side - x - 14
                        height: parent.height
                        viewer: page.file
                        text: page.file.sample
                        size: sample.modelData * page.zoom
                        color: Theme.fg
                    }
                }
            }
            FactsTable { width: parent.width; facts: page.file.facts; topPadding: 14 }
            Text {
                topPadding: 24 * page.zoom
                bottomPadding: 8 * page.zoom
                text: qsTr("Characters")
                color: Theme.accentInk
                font { family: Theme.font; pixelSize: 12 * page.zoom; weight: Font.ExtraBold }
                textFormat: Text.PlainText
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
        }
        footer: Item { width: 1; height: 60 }

        delegate: Item {
            id: row
            required property int index
            readonly property int chosen: Math.floor(page.file.selected / page.columns) === index && page.file.selected >= 0 ? page.file.selected % page.columns : -1
            width: view.width
            height: page.cell

            Item {
            x: page.side
            width: page.columns * page.cell
            height: page.cell
            Rectangle {
                visible: row.chosen >= 0
                x: row.chosen * page.cell + 2
                y: 2
                width: page.cell - 4
                height: page.cell - 4
                radius: 10
                color: Qt.alpha(Theme.accent, 0.28)
                border { width: view.activeFocus ? 2 : 0; color: Theme.focus }
            }
            Rectangle {
                readonly property int under: Math.floor(hover.point.position.x / page.cell)
                visible: hover.hovered && under !== row.chosen && row.index * page.columns + under < page.file.characters
                x: under * page.cell + 2
                y: 2
                width: page.cell - 4
                height: page.cell - 4
                radius: 10
                color: Theme.surface2
            }
            FontText {
                anchors.fill: parent
                viewer: page.file
                first: row.index * page.columns
                cells: page.columns
                size: 24 * page.zoom
                color: Theme.fg
            }
            HoverHandler { id: hover }
            TapHandler {
                onTapped: point => {
                    view.forceActiveFocus();
                    const place = row.index * page.columns + Math.floor(point.position.x / page.cell);
                    if (place < page.file.characters)
                        page.file.selected = place;
                }
            }
            }
        }
        Accessible.role: Accessible.Document
        Accessible.name: page.file.title
        Accessible.description: page.file.selectedName
    }
    ScrollThumb { list: view }
    Component {
        id: fontMenu
        PopupMenu {
            item: chooser
            choices: page.file.fonts.map((name, index) => ({ label: name, checked: index === page.file.font }))
            onChosen: index => { page.file.font = index; closed(); }
            onClosed: { menu.active = false; page.takeFocus(); }
        }
    }
    PageBar {
        id: bar
        pane: page.pane
        visible: page.file.ready
        StatusItem {
            id: chooser
            visible: page.file.fonts.length > 1
            text: visible ? page.file.fonts[page.file.font] : ""
            name: qsTr("Font")
            opens: true
            onClicked: menu.active = true
        }
        StatusItem {
            visible: page.file.selectedCode !== ""
            text: page.file.selectedName !== "" ? page.file.selectedName + " · " + page.file.selectedCode : page.file.selectedCode
            name: qsTr("Character")
        }
        StatusItem { text: qsTr("Read-only"); name: qsTr("State") }
    }
    Loader {
        id: menu
        active: false
        anchors.fill: parent
        z: 50
        Component.onCompleted: sourceComponent = fontMenu
    }
}
