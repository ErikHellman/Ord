// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// Which files open in Ord with a double-click in the file manager
Column {
    id: all

    DefaultAppList { id: list }
    Connections { // another program can change it too
        target: all.Window.window
        function onActiveChanged(): void { if (all.Window.window.active) list.refresh() }
    }

    component Use: PushButton {
        property var entry
        property int groupIndex
        property int typeIndex: -1
        visible: !entry.isOrd || entry.canUndo
        enabled: list.installed
        text: entry.isOrd ? qsTr("Undo") : qsTr("Use Ord")
        onClicked: entry.isOrd ? list.undo(groupIndex, typeIndex) : list.useOrd(groupIndex, typeIndex)
    }

    Text {
        width: parent.width
        visible: !list.installed || list.failed
        topPadding: 6
        text: list.failed ? qsTr("Ord could not change the list of your desktop.") : qsTr("This Ord is not installed, so your desktop cannot open files with it.")
        color: Theme.accentInk
        wrapMode: Text.Wrap
        font { family: Theme.font; pixelSize: 12; weight: Font.DemiBold }
        textFormat: Text.PlainText
    }
    Repeater {
        model: list.groups.length // the rows stay when their content changes
        Column {
            id: group
            required property int index
            readonly property var modelData: list.groups[index]
            property bool open: false
            width: all.width
            SettingRow {
                title: group.modelData.title
                note: qsTr("Open in %1").arg(group.modelData.apps)
                Row {
                    spacing: 6
                    Use { entry: group.modelData; groupIndex: group.index }
                    PushButton { text: group.open ? qsTr("Close") : qsTr("Choose…"); onClicked: group.open = !group.open }
                }
            }
            Repeater {
                model: group.open ? group.modelData.types.length : 0
                Item {
                    id: kind
                    required property int index
                    readonly property var modelData: group.modelData.types[index]
                    width: group.width
                    height: 34
                    Text {
                        x: 16
                        anchors.verticalCenter: parent.verticalCenter
                        text: kind.modelData.title
                        color: Theme.fg
                        font { family: Theme.font; pixelSize: 13; weight: Font.DemiBold }
                        textFormat: Text.PlainText
                    }
                    Text {
                        anchors { right: use.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        width: 200
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        text: kind.modelData.app
                        color: Theme.fgMuted
                        font { family: Theme.font; pixelSize: 13 }
                        textFormat: Text.PlainText
                    }
                    Item {
                        id: use
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        width: 86
                        height: 28
                        Use { anchors.right: parent.right; entry: kind.modelData; groupIndex: group.index; typeIndex: kind.index }
                        Icon {
                            anchors { right: parent.right; rightMargin: 30; verticalCenter: parent.verticalCenter }
                            visible: kind.modelData.isOrd && !kind.modelData.canUndo
                            name: "check"
                            color: Theme.ok
                        }
                    }
                }
            }
        }
    }
}
