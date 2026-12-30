// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// Sort and filter of one column. Each change applies at once. A click beside it closes it.
FocusScope {
    id: panel

    required property TableFilter filter
    required property TableView view
    signal closed

    anchors.fill: parent
    z: 40
    focus: true
    Component.onCompleted: search.takeFocus()
    Keys.onEscapePressed: closed()

    component Order: Rectangle {
        id: order
        property string text
        property bool on: false
        signal clicked
        width: parent.width
        height: 28
        radius: 8
        color: on ? Theme.accentSoft : over.hovered ? Theme.surface3 : "transparent"
        border { width: activeFocus ? 2 : 0; color: Theme.focus }
        activeFocusOnTab: true
        Keys.onSpacePressed: clicked()
        Keys.onReturnPressed: clicked()
        Text {
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            text: order.text
            color: order.on ? Theme.accentInk : Theme.fg
            font { family: Theme.font; pixelSize: 13; weight: Font.DemiBold }
            textFormat: Text.PlainText
        }
        HoverHandler { id: over }
        TapHandler { onTapped: order.clicked() }
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.checked: on
        Accessible.onPressAction: clicked()
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: panel.closed()
        onWheel: event => event.accepted = true
    }
    Rectangle {
        id: card
        readonly property real columnEnd: { panel.view.places; return panel.view.x + panel.view.leftOf(panel.filter.column) + panel.view.widthOf(panel.filter.column); }
        x: Math.round(Math.max(8, Math.min(columnEnd - width, panel.width - width - 8)))
        y: panel.view.y + panel.view.headerHeight + 4
        width: Math.min(268, panel.width - 16)
        height: Math.min(parts.height + 20, panel.height - y - 8)
        radius: 14
        color: Theme.surface
        border { color: Theme.line; width: Theme.outline }
        clip: true
        transformOrigin: Item.TopRight
        NumberAnimation on opacity { from: 0; to: 1; duration: Theme.quick }
        NumberAnimation on scale { from: 0.96; to: 1; duration: Theme.quickMove; easing.type: Easing.OutCubic }

        MouseArea { anchors.fill: parent }
        Column {
            id: parts
            x: 10
            y: 10
            width: parent.width - 20
            spacing: 6

            Order { text: qsTr("Sort A to Z"); on: panel.filter.order > 0; onClicked: panel.filter.sortBy(false) }
            Order { text: qsTr("Sort Z to A"); on: panel.filter.order < 0; onClicked: panel.filter.sortBy(true) }
            Rectangle { width: parent.width; height: 1; color: Theme.line }

            Rectangle {
                id: condition
                width: parent.width
                height: 28
                radius: 8
                color: pick.hovered ? Theme.surface3 : Theme.surface2
                border { width: activeFocus ? 2 : 0; color: Theme.focus }
                activeFocusOnTab: true
                Keys.onSpacePressed: conditions.active = true
                Keys.onReturnPressed: conditions.active = true
                Text {
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: panel.filter.conditions[panel.filter.condition]
                    color: Theme.fg
                    font { family: Theme.font; pixelSize: 13; weight: Font.DemiBold }
                    textFormat: Text.PlainText
                }
                Icon {
                    anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    width: 12
                    height: 12
                    name: "chevron-down"
                    color: Theme.fgMuted
                }
                HoverHandler { id: pick }
                TapHandler { onTapped: conditions.active = true }
                Accessible.role: Accessible.ButtonMenu
                Accessible.name: qsTr("Condition") + ", " + panel.filter.conditions[panel.filter.condition]
                Accessible.onPressAction: conditions.active = true
            }
            Row {
                visible: panel.filter.fields > 0
                width: parent.width
                spacing: 6
                Field {
                    id: first
                    width: panel.filter.fields === 2 ? (parent.width - 6) / 2 : parent.width
                    hint: panel.filter.fields === 2 ? qsTr("From") : qsTr("Value")
                    onEdited: panel.filter.text = text
                    onSubmitted: panel.closed()
                }
                Field {
                    id: second
                    visible: panel.filter.fields === 2
                    width: (parent.width - 6) / 2
                    hint: qsTr("To")
                    onEdited: panel.filter.to = text
                    onSubmitted: panel.closed()
                }
                Component.onCompleted: { first.text = panel.filter.text; second.text = panel.filter.to; }
                Connections {
                    target: panel.filter
                    function onChanged(): void {
                        if (first.text !== panel.filter.text) first.text = panel.filter.text;
                        if (second.text !== panel.filter.to) second.text = panel.filter.to;
                    }
                }
            }
            Rectangle { width: parent.width; height: 1; color: Theme.line }

            Field {
                id: search
                width: parent.width
                hint: qsTr("Find values")
                onEdited: panel.filter.search = text
                onSubmitted: panel.closed()
                onStepped: down => {
                    if (down && values.count > 0) {
                        values.currentIndex = 0;
                        values.forceActiveFocus();
                    }
                }
            }
            ListView {
                id: values
                width: parent.width
                height: Math.min(count, 9) * 26
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: panel.filter
                currentIndex: -1
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Space)
                        panel.filter.toggle(currentIndex);
                    else if (event.key === Qt.Key_Up && currentIndex <= 0)
                        search.takeFocus();
                    else if (event.key === Qt.Key_Up)
                        --currentIndex;
                    else if (event.key === Qt.Key_Down)
                        currentIndex = Math.min(count - 1, currentIndex + 1);
                    else
                        return;
                    event.accepted = true;
                }
                delegate: Item {
                    id: line
                    required property int index
                    required property string value
                    required property string rows
                    required property bool shown
                    width: values.width
                    height: 26
                    Rectangle {
                        anchors.fill: parent
                        radius: 7
                        color: Theme.surface3
                        opacity: values.activeFocus && values.currentIndex === line.index ? 1 : on.hovered ? 0.6 : 0
                    }
                    Rectangle {
                        x: 6
                        anchors.verticalCenter: parent.verticalCenter
                        width: 15
                        height: 15
                        radius: 4
                        color: line.shown ? Theme.accent : "transparent"
                        border { width: line.shown ? 0 : 1.5; color: Theme.fgMuted }
                        Icon { anchors.centerIn: parent; width: 12; height: 12; name: "check"; color: Theme.accentFg; visible: line.shown }
                    }
                    Text {
                        x: 29
                        width: parent.width - x - amount.implicitWidth - 16
                        anchors.verticalCenter: parent.verticalCenter
                        text: line.value
                        elide: Text.ElideRight
                        color: Theme.fg
                        font { family: Theme.font; pixelSize: 13 }
                        textFormat: Text.PlainText
                    }
                    Text {
                        id: amount
                        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        text: line.rows
                        color: Theme.fgMuted
                        font { family: Theme.font; pixelSize: 12; features: { "tnum": 1 } }
                        textFormat: Text.PlainText
                    }
                    HoverHandler { id: on }
                    TapHandler { onTapped: panel.filter.toggle(line.index) }
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: line.value
                    Accessible.description: qsTr("%1 rows").arg(line.rows)
                    Accessible.checkable: true
                    Accessible.checked: line.shown
                    Accessible.onToggleAction: panel.filter.toggle(line.index)
                }
                ScrollThumb { list: values; parent: values }
            }
            Text {
                visible: text !== ""
                width: parent.width
                text: panel.filter.more
                color: Theme.fgMuted
                font { family: Theme.font; pixelSize: 12 }
                textFormat: Text.PlainText
            }
            Row {
                spacing: 6
                PushButton { text: qsTr("All"); onClicked: panel.filter.setAll(true) }
                PushButton { text: qsTr("None"); onClicked: panel.filter.setAll(false) }
                PushButton { text: qsTr("Clear Filter"); enabled: panel.filter.filters; onClicked: panel.filter.clear() }
            }
        }
    }
    Loader {
        id: conditions
        anchors.fill: parent
        active: false
        Component.onCompleted: setSource("PopupMenu.qml", {
            item: condition,
            choices: Qt.binding(() => panel.filter.conditions.map((label, index) => ({ label: label, checked: index === panel.filter.condition })))
        })
        onLoaded: {
            item.chosen.connect(index => {
                panel.filter.condition = index;
                conditions.active = false;
                if (panel.filter.fields > 0)
                    first.takeFocus();
                else
                    condition.forceActiveFocus();
            });
            item.closed.connect(() => { conditions.active = false; condition.forceActiveFocus(); });
        }
    }
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Filter %1").arg(filter.title)
}
