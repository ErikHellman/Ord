// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

Window {
    id: root

    required property var desktop
    required property var program
    property int page: 0

    readonly property int full: 760
    width: 640 + 2 * frame.margin
    height: Math.min(full, Screen.desktopAvailableHeight - 60) + 2 * frame.margin
    // A window that cannot change its size floats, also on desktops that tile.
    minimumWidth: width
    maximumWidth: width
    minimumHeight: height
    maximumHeight: height
    title: qsTr("Settings") + " – Ord"
    color: frame.floating ? "transparent" : Theme.canvas
    flags: frame.system ? Qt.Window : Qt.Window | Qt.FramelessWindowHint

    function showPrivacy(): void {
        open(0);
        Qt.callLater(general.showPrivacy);
    }
    function open(number: int): void {
        if (page !== number)
            program.settingsPageShown(number);
        page = number;
        number === 1 ? shortcuts.takeFocus() : general.forceActiveFocus();
    }

    WindowFrame {
        id: frame
        anchors.fill: parent

        WindowShadow {
            anchors.fill: canvas
            visible: frame.shadowed
            opacity: root.active ? 1 : 0.6
        }
        Rectangle {
            id: canvas
            anchors { fill: parent; margins: frame.margin }
            color: Theme.canvas
            radius: frame.shadowed ? 14 : 0

            Item {
                id: top
                anchors { left: parent.left; right: parent.right; top: parent.top }
                height: 48
                DragHandler { target: null; onActiveChanged: if (active) root.startSystemMove() }
                Text {
                    anchors.centerIn: parent
                    text: qsTr("Settings")
                    color: Theme.fg
                    opacity: root.active ? 1 : 0.5
                    font { family: Theme.font; pixelSize: 15; weight: Font.ExtraBold }
                    textFormat: Text.PlainText
                }
                WindowButton {
                    readonly property bool atLeft: root.desktop.leftButtons.includes(WindowButton.Close)
                    visible: !frame.system
                    x: atLeft ? 12 : parent.width - width - 12
                    anchors.verticalCenter: parent.verticalCenter
                    kind: WindowButton.Close
                    ink: Theme.fgMuted
                    onClicked: root.close()
                }
            }
            Segments {
                id: pages
                anchors { top: top.bottom; horizontalCenter: parent.horizontalCenter }
                label: qsTr("Page")
                options: [qsTr("General"), qsTr("Shortcuts")]
                current: root.page
                onChosen: index => root.open(index)
            }
            FocusScope {
                id: content
                anchors { fill: parent; topMargin: 92; margins: 12 }
                focus: true
                Keys.onPressed: event => {
                    const control = event.modifiers === Qt.ControlModifier;
                    if (event.key === Qt.Key_Escape || (control && (event.key === Qt.Key_W || event.key === Qt.Key_Comma)))
                        root.close();
                    else if (control && event.key === Qt.Key_Q)
                        root.program.quit();
                    else if (control && (event.key === Qt.Key_1 || event.key === Qt.Key_2))
                        root.open(event.key - Qt.Key_1);
                    else if ((event.modifiers & Qt.ControlModifier) && (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab))
                        root.open(1 - root.page);
                    else
                        return;
                    event.accepted = true;
                }
                Rectangle {
                    anchors.fill: parent
                    radius: 20
                    color: Theme.surface
                    border { color: Theme.line; width: Theme.outline }
                }
                component Page: FocusScope {
                    property int number
                    readonly property bool here: root.page === number
                    anchors.fill: parent
                    opacity: here ? 1 : 0
                    visible: opacity > 0
                    enabled: here
                    transform: Translate { y: here ? 0 : 6; Behavior on y { NumberAnimation { duration: Theme.quickMove } } }
                    Behavior on opacity { NumberAnimation { duration: Theme.quick } }
                }
                Page {
                    number: 0
                    focus: true
                    SettingsGeneral {
                        id: general
                        anchors { fill: parent; margins: 1 }
                        focus: true
                        onPrivacyWanted: root.program.showHelp("privacy")
                        onMenuWanted: (opener, choices, then) => menu.open(opener, choices, then)
                    }
                }
                Page {
                    number: 1
                    SettingsShortcuts {
                        id: shortcuts
                        anchors { fill: parent; topMargin: 14; margins: 1 }
                        focus: true
                        onRestoreAllWanted: sure.active = true
                    }
                }
            }
            Loader {
                id: menu
                property var choices
                property var then
                property Item opener
                function open(opener: Item, choices: var, then: var): void {
                    menu.opener = opener;
                    menu.choices = choices;
                    menu.then = then;
                    active = true;
                }
                function done(): void {
                    active = false;
                    opener.forceActiveFocus();
                }
                anchors.fill: parent
                active: false
                sourceComponent: PopupMenu {
                    item: menu.opener
                    choices: menu.choices
                    onClosed: menu.done()
                    onChosen: index => { const then = menu.then; menu.done(); then(index) }
                }
            }
            Loader { // before all keys go back
                id: sure
                anchors.fill: parent
                active: false
                sourceComponent: Rectangle {
                    color: Qt.alpha(Theme.canvas, 0.6)
                    radius: canvas.radius
                    MouseArea { anchors.fill: parent; hoverEnabled: true; onWheel: event => event.accepted = true }
                    Rectangle {
                        anchors.centerIn: parent
                        width: 380
                        height: words.height + 40
                        radius: 20
                        color: Theme.surface
                        border { color: Theme.line; width: Theme.outline }
                        Column {
                            id: words
                            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 20 }
                            spacing: 14
                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: qsTr("Give all commands their usual keys?")
                                color: Theme.fg
                                font { family: Theme.font; pixelSize: 16; weight: Font.ExtraBold }
                                textFormat: Text.PlainText
                            }
                            Row {
                                anchors.right: parent.right
                                spacing: 8
                                PushButton { text: qsTr("Cancel"); onClicked: { sure.active = false; shortcuts.takeFocus() } }
                                PushButton {
                                    text: qsTr("Reset All")
                                    main: true
                                    Component.onCompleted: forceActiveFocus()
                                    Keys.onEscapePressed: { sure.active = false; shortcuts.takeFocus() }
                                    onClicked: { Settings.shortcuts.restoreAll(); sure.active = false; shortcuts.takeFocus() }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
