// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

FocusScope {
    id: page

    readonly property var shortcuts: Settings.shortcuts
    property int recorded: -1 // the row that waits for a key
    signal restoreAllWanted

    function takeFocus(): void { search.takeFocus() }
    function record(row: int): void {
        list.currentIndex = row;
        recorded = row;
        shortcuts.recording(row);
    }
    function stop(): void {
        recorded = -1;
        list.forceActiveFocus();
    }
    onVisibleChanged: if (!visible) recorded = -1

    Row {
        id: head
        x: 28
        width: parent.width - 56
        spacing: 10
        Field {
            id: search
            width: head.width - reset.width - 10
            hint: qsTr("Search commands or keys, such as Ctrl+K")
            onTextChanged: { page.recorded = -1; page.shortcuts.filter = text; list.currentIndex = -1 }
            onStepped: down => { if (down && list.count > 0) { list.currentIndex = 0; list.forceActiveFocus() } }
            input.Keys.onEscapePressed: event => { if (text !== "") input.clear(); else event.accepted = false }
        }
        PushButton {
            id: reset
            text: qsTr("Reset All…")
            enabled: page.shortcuts.changes > 0
            onClicked: page.restoreAllWanted()
        }
    }

    ListView {
        id: list
        anchors { fill: parent; leftMargin: 16; rightMargin: 16; topMargin: 42; bottomMargin: 12 }
        model: page.shortcuts
        clip: true
        currentIndex: -1
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) currentIndex = 0
        highlightFollowsCurrentItem: false
        onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
        Keys.onUpPressed: currentIndex > 0 ? --currentIndex : search.takeFocus()
        Keys.onDownPressed: currentIndex = Math.min(count - 1, currentIndex + 1)
        Keys.onReturnPressed: if (currentItem && !currentItem.fixed) page.record(currentIndex)
        Keys.onSpacePressed: if (currentItem && !currentItem.fixed) page.record(currentIndex)
        section.property: "section"
        section.delegate: Text {
            required property string section
            x: 12
            topPadding: 16
            bottomPadding: 6
            text: section
            color: Theme.accentInk
            font { family: Theme.font; pixelSize: 12; weight: Font.ExtraBold }
            textFormat: Text.PlainText
        }
        delegate: Item {
            id: row
            required property int index
            required property string title
            required property var keys
            required property string more
            required property bool changed
            required property bool fixed
            readonly property bool recording: page.recorded === index
            property var tried: ({}) // the last key during a recording
            property var pressed: null
            function use(): void {
                page.shortcuts.set(index, pressed.key, pressed.modifiers);
                page.stop();
                glow.restart();
            }

            Accessible.role: Accessible.ListItem
            Accessible.name: title + ", " + (keys.length > 0 ? keys.join("+") : qsTr("no key"))
            Accessible.focusable: true
            Accessible.focused: ListView.isCurrentItem && ListView.view.activeFocus

            width: ListView.view.width
            height: 34 + (recording ? 34 : 0)
            Behavior on height { NumberAnimation { duration: Theme.quickMove; easing.type: Easing.OutCubic } }

            Rectangle {
                id: band
                anchors { fill: parent; topMargin: 1; bottomMargin: 1 }
                radius: 10
                color: Theme.accentSoft
                opacity: row.recording || (list.currentIndex === row.index && list.activeFocus) ? 1 : over.hovered && !row.fixed ? 0.4 : 0
                NumberAnimation { id: glow; target: band; property: "opacity"; from: 1; to: 0; duration: Theme.medium * 3 }
            }
            Text {
                anchors { left: parent.left; leftMargin: 12; right: ends.left; rightMargin: 10 }
                height: 34
                verticalAlignment: Text.AlignVCenter
                text: row.title
                elide: Text.ElideRight
                color: row.fixed ? Theme.fgMuted : Theme.fg
                font { family: Theme.font; pixelSize: 14; weight: Font.DemiBold }
                textFormat: Text.PlainText
            }
            Row {
                id: ends
                anchors { right: parent.right; rightMargin: 12 }
                height: 34
                spacing: 8
                Text {
                    visible: row.more !== "" && !row.recording
                    height: 34
                    verticalAlignment: Text.AlignVCenter
                    text: row.more
                    color: Theme.fgMuted
                    font { family: Theme.font; pixelSize: 12 }
                    textFormat: Text.PlainText
                }
                IconButton {
                    visible: row.changed && !row.recording
                    anchors.verticalCenter: parent.verticalCenter
                    width: 24; height: 24
                    icon: "undo"
                    label: qsTr("Back to the usual key")
                    onClicked: page.shortcuts.restore(row.index)
                }
                Rectangle {
                    id: key
                    anchors.verticalCenter: parent.verticalCenter
                    width: row.recording ? 150 : row.keys.length > 0 ? caps.width + 8 : add.implicitWidth + 20
                    height: 26
                    radius: 8
                    color: row.recording ? Theme.surface : row.changed && row.keys.length > 0 ? Theme.accentSoft : "transparent"
                    border {
                        width: row.recording ? 2 : row.fixed ? 0 : row.changed ? 1.5 : tap.pressed || keyHover.hovered || row.keys.length === 0 ? 1 : 0
                        color: row.recording ? Theme.focus : row.changed ? Theme.accent : Theme.line
                    }
                    SequentialAnimation {
                        id: shake
                        NumberAnimation { target: move; property: "x"; to: 6; duration: 60 }
                        NumberAnimation { target: move; property: "x"; to: -6; duration: 90 }
                        NumberAnimation { target: move; property: "x"; to: 3; duration: 90 }
                        NumberAnimation { target: move; property: "x"; to: 0; duration: 80 }
                    }
                    transform: Translate { id: move }

                    Row {
                        id: caps
                        anchors.centerIn: parent
                        spacing: 3
                        Repeater {
                            model: row.recording ? row.tried.keys ?? [] : row.keys
                            KeyCap { required property string modelData; text: modelData }
                        }
                    }
                    Text {
                        id: add
                        anchors.centerIn: parent
                        visible: row.recording ? (row.tried.keys ?? []).length === 0 : row.keys.length === 0
                        text: row.recording ? qsTr("Press a key") : qsTr("Add")
                        color: Theme.fgMuted
                        font { family: Theme.font; pixelSize: 12; weight: Font.DemiBold }
                        textFormat: Text.PlainText
                    }
                    HoverHandler { id: keyHover }
                    TapHandler {
                        id: tap
                        enabled: !row.fixed
                        onTapped: row.recording ? page.stop() : page.record(row.index)
                    }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Shortcut for %1").arg(row.title)
                    Accessible.description: row.keys.length > 0 ? row.keys.join("+") : qsTr("None")
                    Accessible.onPressAction: if (!row.fixed) page.record(row.index)
                }
            }
            HoverHandler { id: over }

            Loader {
                active: row.recording
                anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 34; leftMargin: 12; rightMargin: 12 }
                height: 34
                sourceComponent: Item {
                    id: recorder
                    readonly property bool asks: (row.tried.question ?? "") !== ""
                    focus: true
                    Speaker {
                        text: recorder.asks ? row.tried.question : (row.tried.keys ?? []).length > 0 ? row.tried.keys.join("+") : qsTr("Press a key")
                    }
                    Component.onCompleted: { row.tried = {}; row.pressed = null; forceActiveFocus() }
                    onActiveFocusChanged: if (!activeFocus && row.recording) page.recorded = -1
                    // Before anything else in the window
                    Keys.onShortcutOverride: event => event.accepted = true
                    Keys.onReleased: event => {
                        if (!row.pressed)
                            row.tried = {};
                        event.accepted = true;
                    }
                    Keys.onPressed: event => {
                        event.accepted = true;
                        const modifiers = event.modifiers & ~Qt.KeypadModifier;
                        if ([Qt.Key_Control, Qt.Key_Shift, Qt.Key_Alt, Qt.Key_Meta, Qt.Key_AltGr].includes(event.key)) {
                            row.pressed = null;
                            const held = { [Qt.Key_Control]: Qt.ControlModifier, [Qt.Key_Shift]: Qt.ShiftModifier, [Qt.Key_Alt]: Qt.AltModifier, [Qt.Key_Meta]: Qt.MetaModifier }[event.key] ?? 0;
                            row.tried = { keys: page.shortcuts.caps(modifiers | held) };
                            return;
                        }
                        if (modifiers === 0) {
                            if (event.key === Qt.Key_Escape || event.key === Qt.Key_Tab)
                                return page.stop();
                            if (event.key === Qt.Key_Backspace || event.key === Qt.Key_Delete)
                                return none.clicked();
                            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                return asks ? row.use() : row.changed ? usual.clicked() : page.stop();
                        }
                        const result = page.shortcuts.check(row.index, event.key, modifiers);
                        row.tried = result;
                        row.pressed = null;
                        if (result.problem !== "") {
                            if (Theme.moves)
                                shake.restart();
                            return;
                        }
                        row.pressed = { key: event.key, modifiers: modifiers };
                        if (result.question === "")
                            row.use();
                    }
                    Text {
                        anchors { left: parent.left; right: buttons.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        text: row.tried.problem || row.tried.question || ""
                        color: recorder.asks ? Theme.accentInk : Theme.danger
                        elide: Text.ElideRight
                        font { family: Theme.font; pixelSize: 12; weight: Font.DemiBold }
                        textFormat: Text.PlainText
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: text
                    }
                    Row {
                        id: buttons
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        spacing: 6
                        PushButton { height: 24; visible: recorder.asks; main: true; text: qsTr("↵ Use It"); activeFocusOnTab: false; onClicked: row.use() }
                        PushButton { id: none; height: 24; text: qsTr("⌫ None"); activeFocusOnTab: false; onClicked: { page.shortcuts.clear(row.index); page.stop() } }
                        PushButton { id: usual; height: 24; visible: row.changed && !recorder.asks; text: qsTr("↵ Default"); activeFocusOnTab: false; onClicked: { page.shortcuts.restore(row.index); page.stop() } }
                        PushButton { height: 24; text: qsTr("Esc Cancel"); activeFocusOnTab: false; onClicked: page.stop() }
                    }
                }
            }
        }
        Text {
            anchors.centerIn: parent
            visible: list.count === 0
            text: qsTr("No command has this name or key")
            color: Theme.fgMuted
            font { family: Theme.font; pixelSize: 14 }
            textFormat: Text.PlainText
        }
    }
    ScrollThumb { list: list }
}
