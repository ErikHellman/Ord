// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

Window {
    id: root

    required property var desktop
    required property Workspace workspace
    readonly property EditorView editor: activePane.editor
    readonly property Pane activePane: workspace.right.active && rightPane.item ? rightPane.item : leftPane

    readonly property string documentName: workspace.document ? workspace.document.name : ""

    width: 960
    height: 680
    readonly property bool sidebarShown: workspace.folder !== null && workspace.sidebarShown
    // A preview beside its text needs as much as a second side.
    readonly property bool besides: workspace.document !== null && workspace.document.previewMode === Document.Beside
    minimumWidth: (sidebarShown ? 480 : 360) + (workspace.isSplit ? 230 : 0) + (besides ? 230 : 0) + 2 * frame.margin
    minimumHeight: 220
    title: (workspace.document && workspace.document.modified ? "• " : "") + documentName + (workspace.folder ? " – " + workspace.folder.name : "") + " – Ord"
    color: "transparent" // The canvas below can be translucent.
    flags: frame.system ? Qt.Window : Qt.Window | Qt.FramelessWindowHint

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
    // What had the keyboard before a menu, a question or the palette
    function giveBack(): void {
        if (sidebar.item && sidebar.focus)
            sidebar.item.focusRows();
        else
            focusEditor();
    }
    onBesidesChanged: if (besides) widen()
    // A window that is too narrow for two sides becomes wider.
    function widen(): void {
        if (root.visibility === Window.Windowed)
            root.width = Math.max(root.width, Math.min(root.minimumWidth, root.Screen.desktopAvailableWidth));
    }
    function focusEditor(): void {
        activePane.takeFocus();
    }
    function openMenu(kind: string, opener: Item): void {
        menu.kind = kind;
        menu.opener = opener;
        menu.active = true;
    }
    Connections {
        target: root.workspace
        function onEditorWanted(): void { root.focusEditor() }
        function onSideChanged(): void {
            if (!(sidebar.item && sidebar.focus) && !root.activePane.activeFocus)
                root.focusEditor();
        }
        function onSplitChanged(): void {
            if (root.workspace.isSplit)
                root.widen();
        }
        function onSidebarWanted(): void { sidebar.item?.focusRows() }
    }
    Connections {
        target: root
        enabled: !root.shown
        function onFrameSwapped(): void { Qt.callLater(() => root.shown = true) }
    }

    WindowFrame {
        id: frame
        anchors.fill: parent
        wantsGlass: root.shown && Settings.translucent && !Theme.highContrast

        WindowShadow {
            anchors.fill: canvas
            visible: frame.shadowed && !frame.tiled
            opacity: root.active ? 1 : 0.6
        }

        Rectangle {
            // Only what no page, field or bar has used gets here.
            Keys.onEscapePressed: event => {
                event.accepted = privacy.active;
                if (privacy.active)
                    Telemetry.noticeRead();
            }
            id: canvas
            anchors.fill: parent
            anchors.margins: frame.margin
            color: frame.glass ? Theme.glass : Theme.canvas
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
                    space: topTools.x - x - 40
                    width: Math.min(wantedWidth, space)
                    workspace: root.workspace
                    opacity: root.active ? 1 : 0.75
                    onListWanted: item => root.openMenu("tabs", item)
                    onMenuWanted: item => root.openMenu("tab", item)
                }
                IconButton {
                    anchors { left: tabs.right; leftMargin: 6; verticalCenter: parent.verticalCenter }
                    icon: "plus"
                    label: qsTr("New tab")
                    onClicked: root.workspace.newTab()
                }
                Row {
                    id: topTools
                    anchors {
                        right: rightButtons.left
                        rightMargin: rightButtons.width > 0 ? 12 : 0
                        verticalCenter: parent.verticalCenter
                    }
                    spacing: 8
                    Loader {
                        active: root.shown && root.workspace.repository !== null && root.workspace.repository.known
                        visible: active
                        opacity: topRow.strength
                        Component.onCompleted: setSource("BranchLabel.qml", {
                            repository: Qt.binding(() => root.workspace.repository),
                            narrow: Qt.binding(() => topRow.width < 760)
                        })
                    }
                    Loader {
                        id: blameButton
                        active: root.shown && root.workspace.git !== null && root.workspace.git.tracked
                        visible: active
                        Component.onCompleted: setSource("IconButton.qml", {
                            icon: "person", label: qsTr("Git blame"),
                            on: Qt.binding(() => root.workspace.git !== null && root.workspace.git.blameShown)
                        })
                        onLoaded: item.clicked.connect(() => root.workspace.runCommand("git-blame"))
                    }
                    Loader {
                        id: annotate
                        readonly property PdfViewer pdf: root.workspace.document ? root.workspace.document.viewer as PdfViewer : null
                        readonly property PdfMarks marks: pdf && pdf.ready ? pdf.marks : null
                        active: root.shown && marks !== null
                        visible: active
                        Component.onCompleted: setSource("IconButton.qml", {
                            icon: "pen", label: qsTr("Annotation bar"), width: 30, height: 30,
                            on: Qt.binding(() => annotate.marks !== null && annotate.marks.open)
                        })
                        onLoaded: item.clicked.connect(() => root.workspace.runCommand("annotation-bar"))
                    }
                    Loader {
                        readonly property Document document: root.workspace.document
                        active: root.shown && document !== null && document.previewName !== ""
                        visible: active
                        Component.onCompleted: setSource("PreviewSwitch.qml", {
                            document: Qt.binding(() => root.workspace.document),
                            workspace: root.workspace
                        })
                    }
                    Loader {
                        id: bytesSwitch
                        readonly property Document document: root.workspace.document
                        active: root.shown && document !== null && document.switchName !== ""
                        visible: active
                        Component.onCompleted: setSource("Segments.qml", {
                            label: qsTr("View"),
                            options: Qt.binding(() => [bytesSwitch.document ? bytesSwitch.document.switchName : "", qsTr("Hex")]),
                            current: Qt.binding(() => bytesSwitch.document && bytesSwitch.document.showsHex ? 1 : 0)
                        })
                        onLoaded: item.chosen.connect(index => {
                            if ((index === 1) !== document.showsHex)
                                root.workspace.runCommand("hex");
                        })
                    }
                    SaveButton {
                        document: root.workspace.document
                        onClicked: root.workspace.save()
                    }
                }
                Buttons {
                    id: rightButtons
                    anchors { right: parent.right; rightMargin: 10 }
                    kinds: frame.floating ? root.desktop.rightButtons : []
                }
            }

            Loader {
                id: sidebar
                // The editor keeps 220 pixels.
                readonly property real wanted: Math.max(180, Math.min(Settings.sidebarWidth, canvas.width - 250))
                property real open: root.sidebarShown ? 1 : 0
                Behavior on open { enabled: root.shown; NumberAnimation { duration: Theme.mediumMove; easing.type: Easing.OutCubic } }
                anchors { top: topRow.bottom; bottom: parent.bottom; bottomMargin: 10 }
                // It slides out to the left, and the gap goes with it.
                x: 10 - (1 - open) * (wanted + 10)
                width: wanted
                active: root.workspace.folder !== null
                visible: open > 0
                Component.onCompleted: setSource("Sidebar.qml", { workspace: root.workspace })
                onLoaded: {
                    item.menuWanted.connect(opener => root.openMenu("row", opener));
                    item.editorWanted.connect(() => root.focusEditor());
                    if (root.workspace.document && root.workspace.document.unused)
                        item.focusRows();
                }
                onVisibleChanged: if (!visible) root.focusEditor()
            }
            Loader {
                active: sidebar.active && root.shown
                anchors { top: sidebar.top; bottom: sidebar.bottom; left: sidebar.right }
                width: 10
                visible: root.sidebarShown
                Component.onCompleted: setSource("SplitGrip.qml", { label: qsTr("Sidebar width") })
                property real before
                onLoaded: {
                    item.value = Qt.binding(() => sidebar.wanted);
                    item.started.connect(() => before = sidebar.wanted);
                    item.moved.connect(by => Settings.sidebarWidth = before + by);
                    item.reset.connect(() => Settings.sidebarWidth = 230);
                    item.stepped.connect(by => Settings.sidebarWidth += 10 * by);
                }
            }
            Item {
                id: papers
                anchors {
                    left: sidebar.right; right: parent.right; top: topRow.bottom; bottom: parent.bottom
                    leftMargin: 10; rightMargin: 10; bottomMargin: 10
                }
                // Each side keeps 220 pixels, or a half of a window that is too narrow for that.
                readonly property real least: Math.min(220, (width - 10) / 2)
                readonly property real leftWidth: Math.round(Math.max(least,
                    Math.min((width - 10) * root.workspace.splitPart, width - 10 - least)))
                readonly property real rightWidth: width - 10 - leftWidth
                property real open: root.workspace.isSplit ? 1 : 0
                Behavior on open { enabled: root.shown; NumberAnimation { duration: Theme.mediumMove; easing.type: Easing.OutCubic } }

                Pane {
                    id: leftPane
                    focus: true
                    width: Math.round(papers.width - papers.open * (papers.rightWidth + 10))
                    height: parent.height
                    workspace: root.workspace
                    side: root.workspace.left
                    ready: root.shown
                    menuOpen: menu.active
                    onMenuWanted: (kind, opener) => root.openMenu(kind, opener)
                }
                Loader {
                    id: rightPane
                    active: root.workspace.isSplit
                    anchors { left: leftPane.right; leftMargin: 10 }
                    width: papers.rightWidth
                    height: parent.height
                    Component.onCompleted: setSource("Pane.qml", {
                        workspace: root.workspace,
                        side: root.workspace.right,
                        ready: true,
                        menuOpen: Qt.binding(() => menu.active)
                    })
                    onLoaded: item.menuWanted.connect((kind, opener) => root.openMenu(kind, opener))
                }
                Loader {
                    active: root.workspace.isSplit
                    anchors { top: parent.top; bottom: parent.bottom; left: leftPane.right }
                    width: 10
                    Component.onCompleted: setSource("SplitGrip.qml", { label: qsTr("Width of the left side") })
                    property real before
                    function put(width: real): void {
                        root.workspace.splitPart = Math.max(papers.least, Math.min(width, papers.width - 10 - papers.least)) / (papers.width - 10);
                    }
                    onLoaded: {
                        item.value = Qt.binding(() => papers.leftWidth);
                        item.started.connect(() => before = papers.leftWidth);
                        item.moved.connect(by => put(before + by));
                        item.reset.connect(() => root.workspace.splitPart = 0.5);
                        item.stepped.connect(by => put(papers.leftWidth + 20 * by));
                    }
                }
                Loader {
                    active: root.workspace.picker !== null
                    anchors.fill: parent
                    onActiveChanged: if (!active) root.giveBack()
                    Component.onCompleted: setSource("PickerPanel.qml", { picker: Qt.binding(() => root.workspace.picker) })
                }
                Rectangle { // where a tab or a file goes that the user drags
                    readonly property bool shown: drops.half >= 0
                    property int half: 0
                    Connections {
                        target: drops
                        function onHalfChanged(): void { if (drops.half >= 0) parent.half = drops.half }
                    }
                    x: half === 1 ? parent.width - width : 0
                    width: root.workspace.isSplit ? (half === 1 ? papers.rightWidth : papers.leftWidth) : (parent.width - 10) / 2
                    height: parent.height
                    radius: 20
                    color: Theme.accentSoft
                    border { width: 2; color: Theme.focus }
                    opacity: shown ? 0.85 : 0
                    visible: opacity > 0
                    Behavior on opacity { NumberAnimation { duration: Theme.quick } }
                    Icon { anchors.centerIn: parent; width: 40; height: 40; name: "split"; color: Theme.accentInk }
                }
            }

            Loader { // until the user has read it once
                id: privacy
                active: root.shown && Telemetry.noticeWanted
                anchors { horizontalCenter: papers.horizontalCenter; bottom: papers.bottom; bottomMargin: 46 }
                Component.onCompleted: setSource("PrivacyNotice.qml", { most: Qt.binding(() => papers.width - 24) })
                onLoaded: {
                    item.settingsWanted.connect(() => root.workspace.privacyWanted());
                    item.finished.connect(() => root.giveBack());
                }
            }
            DropArea {
                id: drops
                anchors.fill: parent
                property bool tab: false
                property int half: -1 // of the texts: 0 for the left one, 1 for the right one
                property Pane textPane: null
                function over(drag: var): void {
                    const place = mapToItem(tabs, drag.x, drag.y);
                    const inStrip = place.y > -10 && place.y < tabs.height + 8;
                    tabs.gap = tab && inStrip ? tabs.placeAt(place.x) : -1;
                    const inside = mapToItem(papers, drag.x, drag.y);
                    const part = inside.x / papers.width;
                    const over = inside.y >= 0 && part >= 0 && part <= 1;
                    const isRight = root.workspace.isSplit ? inside.x > papers.leftWidth + 5 : part > 0.5;
                    // Files go to a side only at the edges.
                    half = !over || !(tab || (drag.hasUrls && (part < 1 / 3 || part > 2 / 3))) ? -1 : isRight ? 1 : 0;
                    if (!tab && !drag.hasUrls && drag.hasText) {
                        const next = root.workspace.isSplit && isRight ? rightPane.item : leftPane;
                        if (textPane && textPane !== next)
                            textPane.editor.hideDrop();
                        textPane = next.viewing ? null : next;
                        textPane?.editor.showDrop(mapToItem(next.editor, drag.x, drag.y));
                    }
                }
                function end(): void {
                    tabs.gap = -1;
                    half = -1;
                    textPane?.editor.hideDrop();
                    textPane = null;
                }
                onEntered: drag => {
                    tab = root.workspace.isTab(drag.formats);
                    drag.accepted = tab || drag.hasUrls || drag.hasText;
                    if (drag.accepted)
                        over(drag);
                }
                onPositionChanged: drag => over(drag)
                onExited: end()
                onDropped: drop => {
                    if (tab && half >= 0)
                        root.workspace.dropOnSide(half === 0);
                    else if (tab)
                        root.workspace.dropTab(tabs.gap);
                    else if (drop.hasUrls && half >= 0)
                        root.workspace.openUrlsOnSide(drop.urls, half === 0);
                    else if (drop.hasUrls)
                        root.workspace.openUrls(drop.urls);
                    else if (drop.hasText && textPane)
                        textPane.editor.drop(mapToItem(textPane.editor, drop.x, drop.y), drop.text);
                    drop.accept(tab ? Qt.MoveAction : Qt.CopyAction);
                    end();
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
                        root.giveBack();
                    });
                }
            }
            Loader {
                readonly property bool asks: root.workspace.question.title !== undefined
                anchors.fill: parent
                active: false
                onAsksChanged: if (asks) active = true
                Component.onCompleted: setSource("QuestionSheet.qml", { workspace: root.workspace, radius: canvas.radius })
                onLoaded: item.done.connect(() => root.giveBack())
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
