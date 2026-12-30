// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

Window {
    id: root

    required property var desktop
    required property Workspace workspace
    property alias editor: editor

    readonly property string documentName: workspace.document ? workspace.document.name : ""

    width: 960
    height: 680
    minimumWidth: 360
    minimumHeight: 220
    title: (workspace.document && workspace.document.modified ? "• " : "") + documentName + " – Ord"
    color: frame.floating ? "transparent" : Theme.canvas
    flags: Qt.Window | Qt.FramelessWindowHint

    // The first frame has only what is necessary. Parts that are not in it have a loader with a
    // file name, so that not even their code is loaded.
    property bool shown: false
    property int before: Window.Windowed // full screen
    Connections {
        target: root.workspace
        function onFullScreenWanted(): void {
            if (root.visibility === Window.FullScreen) {
                root.visibility = root.before;
            } else {
                root.before = root.visibility;
                root.showFullScreen();
            }
        }
    }
    Connections {
        target: root
        enabled: !root.shown
        function onFrameSwapped(): void { Qt.callLater(() => root.shown = true) }
    }

    WindowFrame {
        id: frame
        anchors.fill: parent

        Loader {
            active: frame.shadowed
            anchors.fill: canvas
            source: active ? "Shadow.qml" : ""
            visible: !frame.tiled
            opacity: root.active ? 1 : 0.6
        }

        Rectangle {
            id: canvas
            anchors.fill: parent
            anchors.margins: frame.margin
            color: Theme.canvas
            radius: frame.shadowed && !frame.tiled ? 14 : 0

            Item {
                id: topRow
                anchors { left: parent.left; right: parent.right; top: parent.top }
                height: 48

                // The title and the buttons are weaker in an inactive window.
                readonly property real strength: root.active ? 1 : 0.5

                DragHandler {
                    target: null
                    onActiveChanged: if (active) root.startSystemMove()
                }
                TapHandler {
                    gesturePolicy: TapHandler.DragThreshold
                    onDoubleTapped: root.toggleMaximized()
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onPressedChanged: {
                        if (pressed)
                            frame.showWindowMenu(topRow.mapToItem(frame, point.position))
                    }
                }

                component Buttons: Row {
                    property alias kinds: buttons.model
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    opacity: topRow.strength

                    Repeater {
                        id: buttons
                        WindowButton {
                            required property int modelData
                            kind: modelData
                            ink: Theme.fgMuted
                            onClicked: root.press(kind)
                        }
                    }
                }
                Buttons {
                    id: leftButtons
                    anchors { left: parent.left; leftMargin: 10 }
                    kinds: frame.floating ? root.desktop.leftButtons : []
                }
                TabStrip {
                    id: tabs
                    anchors {
                        left: leftButtons.right
                        leftMargin: leftButtons.width > 0 ? 12 : 0
                        verticalCenter: parent.verticalCenter
                    }
                    space: saveButton.x - x - 40
                    width: Math.min(wantedWidth, space)
                    workspace: root.workspace
                    opacity: root.active ? 1 : 0.75
                    onListWanted: item => {
                        menu.kind = "tabs";
                        menu.opener = item;
                        menu.active = true;
                    }
                }
                IconButton {
                    anchors { left: tabs.right; leftMargin: 6; verticalCenter: parent.verticalCenter }
                    icon: "plus"
                    label: qsTr("New tab")
                    onClicked: root.workspace.newTab()
                }
                SaveButton {
                    id: saveButton
                    anchors {
                        right: rightButtons.left
                        rightMargin: rightButtons.width > 0 ? 12 : 0
                        verticalCenter: parent.verticalCenter
                    }
                    document: root.workspace.document
                    onClicked: root.workspace.save()
                }
                Buttons {
                    id: rightButtons
                    anchors { right: parent.right; rightMargin: 10 }
                    kinds: frame.floating ? root.desktop.rightButtons : []
                }
            }

            Rectangle {
                id: paper
                anchors {
                    left: parent.left; right: parent.right; top: topRow.bottom; bottom: parent.bottom
                    leftMargin: 10; rightMargin: 10; bottomMargin: 10
                }
                radius: 20
                color: Theme.surface
                border.color: Theme.line

                EditorView {
                    id: editor
                    anchors { fill: parent; leftMargin: 7; rightMargin: 7; topMargin: 12; bottomMargin: 2 }
                    focus: true
                    document: root.workspace.document
                    font { family: Settings.fontFamily; pixelSize: Settings.fontSize }
                    wrap: Settings.wrap
                    lineNumbers: Settings.lineNumbers
                    smartMarkdown: Settings.smartMarkdown
                    search: root.workspace.search
                    topInset: findBar.active ? findBar.height + 8 : 0
                    bottomInset: 44
                    textColor: Theme.fg
                    syntaxColors: Theme.syntax
                    caretColor: Theme.focus
                    selectionColor: Theme.selection
                    currentLineColor: Theme.currentLine
                    matchColor: Theme.accentSoft
                    matchBorderColor: Theme.accent
                    gutterColor: Theme.gutter
                    caretLineColor: Theme.accentInk
                    motion: Settings.typingAnimations ? Theme.motion : 0
                    transform: Translate { id: rise }
                    ParallelAnimation {
                        id: arrival
                        NumberAnimation { target: editor; property: "opacity"; from: 0; to: 1; duration: Theme.moves ? Theme.medium : Theme.quick }
                        NumberAnimation { target: rise; property: "y"; from: Theme.moves ? 4 : 0; to: 0; duration: Theme.mediumMove; easing.type: Easing.OutCubic }
                    }
                    Connections {
                        target: root.workspace
                        function onArrived(): void {
                            if (root.shown && Theme.quick > 0)
                                arrival.restart();
                        }
                    }
                    onMenuWanted: at => {
                        clicked.x = at.x;
                        clicked.y = at.y;
                        menu.kind = "edit";
                        menu.opener = clicked;
                        menu.active = true;
                    }
                    Item { id: clicked; height: 20 }
                    Keys.priority: Keys.AfterItem // Escape first goes back to one caret
                    Keys.onEscapePressed: {
                        if (root.workspace.search)
                            root.workspace.search.close();
                    }
                }
                Loader {
                    readonly property bool wanted: root.workspace.document !== null && root.workspace.document.unused
                        && root.workspace.picker === null
                    active: root.shown && (wanted || opacity > 0)
                    anchors { fill: parent; topMargin: findBar.active ? 70 : 12; bottomMargin: 56 }
                    opacity: wanted && root.shown ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Theme.quick } }
                    Component.onCompleted: setSource("StartHint.qml", { workspace: root.workspace })
                }
                Loader {
                    id: findBar
                    anchors { top: parent.top; topMargin: 12; horizontalCenter: parent.horizontalCenter }
                    active: root.workspace.search !== null && root.workspace.search.open
                    Component.onCompleted: setSource("FindBar.qml", {
                        width: Qt.binding(() => Math.min(560, paper.width - 24)),
                        search: Qt.binding(() => root.workspace.search)
                    })
                    onLoaded: item.closed.connect(() => editor.forceActiveFocus())
                }
                Loader { // appears just after the text
                    id: statusBar
                    anchors { bottom: parent.bottom; bottomMargin: 8; horizontalCenter: parent.horizontalCenter }
                    active: root.shown
                    opacity: status === Loader.Ready ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Theme.quick } }
                    Component.onCompleted: setSource("StatusBar.qml", {
                        workspace: root.workspace,
                        editor: editor,
                        room: Qt.binding(() => paper.width - 32),
                        menuOpen: Qt.binding(() => menu.active),
                        pointerNear: Qt.binding(() => pointer.hovered && pointer.point.position.y > paper.height - 76
                            && Math.abs(pointer.point.position.x - paper.width / 2) < statusBar.width / 2 + 40)
                    })
                    onLoaded: {
                        item.languageWanted.connect(() => root.workspace.pickLanguage());
                        item.lineWanted.connect(() => root.workspace.goToLine());
                        item.menuWanted.connect((kind, opener) => {
                            menu.kind = kind;
                            menu.opener = opener;
                            menu.active = true;
                        });
                    }
                }
                HoverHandler { id: pointer }
                Loader {
                    active: root.workspace.picker !== null
                    anchors.fill: parent
                    onActiveChanged: if (!active) editor.forceActiveFocus()
                    Component.onCompleted: setSource("PickerPanel.qml", { picker: Qt.binding(() => root.workspace.picker) })
                }
                WheelHandler {
                    acceptedModifiers: Qt.ControlModifier
                    onWheel: event => Settings.zoomBy(Math.pow(1.1, event.angleDelta.y / 120))
                }
                PinchHandler {
                    target: null
                    property real begin: 1
                    onActiveChanged: begin = Settings.zoom
                    onActiveScaleChanged: Settings.zoomBy(begin * activeScale / Settings.zoom)
                }
                ScrollMark {
                    anchors { right: parent.right; rightMargin: 3; top: parent.top; topMargin: 18; bottom: parent.bottom; bottomMargin: 18 }
                    editor: editor
                }

                Text {
                    anchors.centerIn: parent
                    visible: text !== ""
                    text: root.workspace.document ? root.workspace.document.error : ""
                    color: Theme.fgMuted
                    font { family: Theme.font; pixelSize: 15 }
                    textFormat: Text.PlainText
                }
            }

            DropArea {
                id: drops
                anchors.fill: parent
                property bool tab: false
                function over(drag: var): void {
                    const place = mapToItem(tabs, drag.x, drag.y);
                    const inStrip = place.y > -10 && place.y < tabs.height + 8;
                    tabs.gap = tab && inStrip ? tabs.placeAt(place.x) : -1;
                    const text = !tab && !drag.hasUrls && drag.hasText;
                    if (text)
                        editor.showDrop(mapToItem(editor, drag.x, drag.y));
                }
                onEntered: drag => {
                    tab = root.workspace.isTab(drag.formats);
                    drag.accepted = tab || drag.hasUrls || drag.hasText;
                    if (drag.accepted)
                        over(drag);
                }
                onPositionChanged: drag => over(drag)
                onExited: {
                    tabs.gap = -1;
                    editor.hideDrop();
                }
                onDropped: drop => {
                    if (tab)
                        root.workspace.dropTab(tabs.gap);
                    else if (drop.hasUrls)
                        root.workspace.openUrls(drop.urls);
                    else if (drop.hasText)
                        editor.drop(mapToItem(editor, drop.x, drop.y), drop.text);
                    drop.accept(tab ? Qt.MoveAction : Qt.CopyAction);
                    tabs.gap = -1;
                    editor.hideDrop();
                    root.requestActivate();
                }
            }
            Loader {
                id: menu
                property string kind
                property Item opener
                active: false
                anchors.fill: parent
                Component.onCompleted: setSource("PopupMenu.qml", {
                    item: Qt.binding(() => menu.opener),
                    choices: Qt.binding(() => root.workspace.choices(menu.kind))
                })
                onLoaded: {
                    item.chosen.connect(index => {
                        const kind = menu.kind;
                        item.closed(); // the choice may give the keyboard to something else
                        root.workspace.choose(kind, index);
                    });
                    item.closed.connect(() => {
                        menu.active = false;
                        editor.forceActiveFocus();
                    });
                }
            }
            Loader {
                readonly property bool asks: root.workspace.question.title !== undefined
                anchors.fill: parent
                active: false
                onAsksChanged: if (asks) active = true
                Component.onCompleted: setSource("QuestionSheet.qml", { workspace: root.workspace, radius: canvas.radius })
                onLoaded: item.done.connect(() => editor.forceActiveFocus())
            }
        }
    }

    function press(kind: int): void {
        if (kind === WindowButton.Minimize)
            root.showMinimized();
        else if (kind === WindowButton.Maximize)
            root.toggleMaximized();
        else
            root.close();
    }

    function toggleMaximized(): void {
        if (root.visibility === Window.Maximized)
            root.showNormal();
        else
            root.showMaximized();
    }
}
