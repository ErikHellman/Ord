// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// What to do with an empty document. Goes away with the first character.
Item {
    id: hint

    required property Workspace workspace
    readonly property var recent: workspace.recentFiles()
    readonly property int line: 28
    readonly property int most: Math.floor((height - 4 * line - 30) / line)

    visible: opacity > 0
    enabled: opacity === 1

    component Line: Item {
        id: row
        property alias label: words.text
        property string icon
        property var keys: []
        signal chosen
        width: 216
        height: hint.line

        Rectangle {
            anchors.fill: parent
            radius: 8
            color: Theme.surface2
            visible: hover.hovered
        }
        Icon {
            id: picture
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            visible: row.icon !== ""
            name: row.icon
            color: words.color
        }
        Text {
            id: words
            anchors { left: parent.left; leftMargin: row.icon ? 30 : 10; right: caps.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
            elide: Text.ElideMiddle
            color: hover.hovered ? Theme.fg : Theme.fgMuted
            font { family: Theme.font; pixelSize: 13; weight: Font.DemiBold }
            textFormat: Text.PlainText
        }
        Row {
            id: caps
            anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
            spacing: 3
            Repeater {
                model: row.keys
                KeyCap { required property string modelData; text: modelData }
            }
        }
        HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
        TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: row.chosen() }
        Accessible.role: Accessible.Button
        Accessible.name: label
        Accessible.onPressAction: chosen()
    }

    Column {
        anchors.centerIn: parent
        visible: hint.height >= 4 * hint.line && hint.width >= 230
        Line {
            label: qsTr("Open a file")
            keys: Settings.shortcuts.changes, hint.workspace.keysOf("open")
            onChosen: hint.workspace.runCommand("open")
        }
        Line {
            label: qsTr("Open a folder")
            keys: Settings.shortcuts.changes, hint.workspace.keysOf("open-folder")
            onChosen: hint.workspace.runCommand("open-folder")
        }
        Line {
            label: qsTr("Everything else")
            keys: Settings.shortcuts.changes, hint.workspace.keysOf("palette")
            onChosen: hint.workspace.runCommand("palette")
        }
        Line {
            label: qsTr("Keyboard shortcuts")
            keys: Settings.shortcuts.changes, hint.workspace.keysOf("shortcuts")
            onChosen: hint.workspace.runCommand("shortcuts")
        }
        Text {
            visible: hint.recent.length > 0 && hint.most > 0
            height: 30
            leftPadding: 10
            verticalAlignment: Text.AlignBottom
            bottomPadding: 4
            text: qsTr("Recent")
            color: Theme.fgMuted
            font { family: Theme.font; pixelSize: 11; weight: Font.Bold }
        }
        Repeater {
            model: hint.recent.slice(0, Math.max(0, hint.most))
            Line {
                required property string modelData
                readonly property string path: modelData.endsWith("/") ? modelData.slice(0, -1) : modelData
                icon: path === modelData ? "file" : "folder"
                label: hint.workspace.nameOfRecent(modelData)
                onChosen: hint.workspace.openRecent(modelData)
            }
        }
    }
}
