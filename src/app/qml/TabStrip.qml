// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The tabs of a window. One amber pill marks the current tab, and slides to the next one.
Rectangle {
    id: strip

    required property Workspace workspace
    readonly property real wantedWidth: list.contentWidth + 6
    // The space that the strip can have
    required property real space
    readonly property bool overflows: wantedWidth > space
    // Where a tab that comes from another window goes, or -1 without one
    property int gap: -1
    signal listWanted(Item item)
    signal menuWanted(Item item)

    // The place between the tabs that is nearest to this point of the strip
    function placeAt(x: real): int {
        const inside = mapToItem(list.contentItem, x, 0).x;
        for (let i = 0; i < list.count; ++i) {
            const tab = list.itemAtIndex(i);
            if (tab && inside < tab.x + tab.width / 2)
                return i;
        }
        return list.count;
    }

    implicitWidth: wantedWidth
    height: 34
    radius: 17
    color: Theme.surface2

    ListView {
        id: list
        anchors { fill: parent; margins: 3; rightMargin: strip.overflows ? 31 : 3 }
        orientation: ListView.Horizontal
        clip: contentWidth > width + 1
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        model: strip.workspace
        currentIndex: strip.workspace.current
        highlightFollowsCurrentItem: false
        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

        highlight: Rectangle {
            readonly property Item tab: list.currentItem
            x: tab ? tab.x : 0
            width: tab ? tab.width : 0
            height: 28
            radius: 14
            color: Theme.accentSoft
            border.color: Theme.accent
            Behavior on x { enabled: Theme.moves; SpringAnimation { spring: 5; damping: 0.42; epsilon: 0.3 } }
            Behavior on width { NumberAnimation { duration: Theme.quickMove; easing.type: Easing.OutCubic } }
        }
        moveDisplaced: Transition { NumberAnimation { property: "x"; duration: Theme.quickMove; easing.type: Easing.OutCubic } }
        removeDisplaced: Transition { NumberAnimation { property: "x"; duration: Theme.quickMove; easing.type: Easing.OutCubic } }

        delegate: Item {
            id: tab

            required property int index
            required property var document
            required property string folder
            required property bool preview // for a file that the user only looks at
            required property bool beside // shows on the other side
            readonly property bool current: ListView.isCurrentItem
            readonly property bool modified: document ? document.modified : false

            width: Math.min(Math.ceil(label.implicitWidth), current ? 340 : 170) + 44
            height: 28
            z: drag.active ? 2 : 1
            Behavior on width { NumberAnimation { duration: Theme.quickMove; easing.type: Easing.OutCubic } }

            Rectangle {
                anchors.fill: parent
                radius: 14
                color: Theme.surface3
                opacity: tab.beside ? 1 : hover.hovered && !tab.current ? 0.8 : 0
                Behavior on opacity { NumberAnimation { duration: Theme.quick } }
            }
            Text {
                id: label
                anchors { left: parent.left; leftMargin: 14; verticalCenter: parent.verticalCenter }
                width: parent.width - 44
                elide: Text.ElideMiddle
                text: (tab.document ? tab.document.name : "") + (tab.folder ? "  " + tab.folder : "")
                color: tab.current ? Theme.accentInk : Theme.fgMuted
                font { family: Theme.font; pixelSize: 13; weight: Font.Bold; italic: tab.preview }
                textFormat: Text.PlainText
            }
            Item {
                id: mark
                anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
                width: 20; height: 20

                Rectangle { // unsaved changes
                    anchors.centerIn: parent
                    width: 8; height: 8; radius: 4
                    color: Theme.accent
                    scale: tab.modified && !hover.hovered ? 1 : 0
                    Behavior on scale { NumberAnimation { duration: Theme.quickMove; easing.type: Easing.OutCubic } }
                }
                Rectangle {
                    anchors.fill: parent
                    radius: 10
                    color: Theme.fg
                    opacity: closeHover.hovered ? 0.14 : 0
                }
                Icon {
                    anchors.centerIn: parent
                    width: 14; height: 14
                    name: tab.beside && !hover.hovered ? "split" : "close"
                    color: tab.current ? Theme.accentInk : Theme.fgMuted
                    opacity: hover.hovered || (tab.beside && !tab.modified) ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Theme.quick } }
                }
                HoverHandler { id: closeHover }
                TapHandler {
                    gesturePolicy: TapHandler.ReleaseWithinBounds
                    onTapped: strip.workspace.close(tab.index)
                }
            }
            HoverHandler { id: hover }
            TapHandler {
                acceptedButtons: Qt.LeftButton
                onPressedChanged: {
                    if (!pressed || closeHover.hovered)
                        return;
                    if (point.modifiers & Qt.AltModifier)
                        strip.workspace.showTabAside(tab.index);
                    else
                        strip.workspace.select(tab.index);
                }
                onDoubleTapped: strip.workspace.keep(tab.index)
            }
            TapHandler {
                acceptedButtons: Qt.MiddleButton
                onTapped: strip.workspace.close(tab.index)
            }
            TapHandler {
                acceptedButtons: Qt.RightButton
                onPressedChanged: {
                    if (pressed) {
                        strip.workspace.setMenuTab(tab.index);
                        strip.menuWanted(tab);
                    }
                }
            }
            DragHandler {
                id: drag
                target: null
                xAxis.enabled: true
                yAxis.enabled: true
                // The tab changes places as soon as the pointer is over another one.
                onCentroidChanged: {
                    if (!active)
                        return;
                    // Far out of the strip, it is on its way to another window.
                    if (Math.abs(centroid.position.y - tab.height / 2) > 44) {
                        strip.workspace.dragTab(tab.index, strip);
                        return;
                    }
                    const x = tab.mapToItem(list.contentItem, centroid.position.x, 0).x;
                    const over = list.indexAt(x, 14);
                    const other = over >= 0 ? list.itemAtIndex(over) : null;
                    if (!other || over === tab.index)
                        return;
                    const middle = other.x + other.width / 2;
                    if (over > tab.index ? x > middle : x < middle)
                        strip.workspace.move(tab.index, over);
                }
            }
            Tip {
                shown: hover.hovered && !drag.active
                text: tab.document ? tab.document.shownPath : ""
            }

            Accessible.role: Accessible.PageTab
            Accessible.name: label.text
            Accessible.selected: tab.current
            Accessible.description: tab.beside ? qsTr("Beside") : tab.modified ? qsTr("Unsaved changes") : tab.preview ? qsTr("Preview") : ""
            Accessible.onPressAction: strip.workspace.select(tab.index)
        }
    }
    Rectangle {
        visible: strip.gap >= 0
        readonly property Item before: strip.gap > 0 ? list.itemAtIndex(strip.gap - 1) : null
        x: 2 + (before ? before.x + before.width - list.contentX : 0)
        y: 6
        width: 3
        height: strip.height - 12
        radius: 1.5
        color: Theme.accent
    }
    IconButton {
        id: all
        visible: strip.overflows
        anchors { right: parent.right; rightMargin: 3; verticalCenter: parent.verticalCenter }
        icon: "chevron-down"
        label: qsTr("All tabs")
        onClicked: strip.listWanted(all)
    }
    WheelHandler { // a mouse wheel moves the strip sideways
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: event => {
            const step = event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x;
            const end = Math.max(0, list.contentWidth - list.width);
            list.contentX = list.originX + Math.min(end, Math.max(0, list.contentX - list.originX - step / 2));
        }
    }
    Accessible.role: Accessible.PageTabList
    Accessible.name: qsTr("Tabs")
}
