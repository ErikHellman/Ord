// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// Rows of a name and a value, in sections
Column {
    id: table

    property alias facts: rows.model
    property real zoom: Settings.zoom

    Repeater {
        id: rows
        Item {
            id: row
            required property var modelData
            readonly property bool isSection: modelData.section !== undefined
            width: table.width
            height: isSection ? heading.height : Math.max(name.height, value.height) + 14 * table.zoom + 1

            Text {
                id: heading
                visible: row.isSection
                topPadding: 24 * table.zoom
                bottomPadding: 5 * table.zoom
                text: row.isSection ? row.modelData.section : ""
                color: Theme.accentInk
                font { family: Theme.font; pixelSize: 12 * table.zoom; weight: Font.ExtraBold }
                textFormat: Text.PlainText
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Text {
                id: name
                visible: !row.isSection
                y: 7 * table.zoom
                width: Math.min(parent.width * 0.36, 190 * table.zoom)
                wrapMode: Text.Wrap
                text: row.isSection ? "" : row.modelData.name
                color: Theme.fgMuted
                font { family: Theme.font; pixelSize: 13 * table.zoom; weight: Font.DemiBold }
                textFormat: Text.PlainText
                Accessible.ignored: true
            }
            TextEdit {
                id: value
                visible: !row.isSection
                anchors { left: name.right; leftMargin: 14; right: parent.right }
                y: name.y
                wrapMode: TextEdit.Wrap
                readOnly: true
                selectByMouse: true
                text: row.isSection ? "" : row.modelData.value
                color: Theme.fg
                selectionColor: Theme.selection
                selectedTextColor: Theme.fg
                font { family: Theme.font; pixelSize: 13 * table.zoom; features: { "tnum": 1 } }
                textFormat: TextEdit.PlainText
                Accessible.role: Accessible.StaticText
                Accessible.name: row.isSection ? "" : row.modelData.name + ": " + text
            }
            Rectangle {
                visible: !row.isSection
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                height: 1
                color: Theme.line
            }
        }
    }
}
