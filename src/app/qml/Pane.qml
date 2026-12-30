// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// One side of the window: a text with its bars.
FocusScope {
    id: pane

    required property Workspace workspace
    required property Side side
    required property bool ready // the first frame is on the screen
    required property bool menuOpen
    readonly property alias editor: editor
    readonly property bool viewing: side.document !== null && side.document.viewer !== null
    readonly property Preview preview: side.document ? side.document.preview : null
    readonly property bool alone: preview !== null && side.document.previewMode === Document.PreviewOnly
    // The text of a file on a host is not here.
    readonly property bool away: side.document !== null && side.document.remoteState !== Document.Here
    signal menuWanted(string kind, Item opener)

    onActiveFocusChanged: if (activeFocus) side.activate()

    Component.onCompleted: side.editor = editor

    // The keyboard goes to the text, or to what shows in its place.
    function takeFocus(): void {
        forceActiveFocus();
        if (away && remotePanel.item)
            remotePanel.item.forceActiveFocus();
        else if (viewing && viewer.item)
            viewer.item.takeFocus();
        else if (alone && previewPage.item)
            previewPage.item.takeFocus();
        else
            editor.forceActiveFocus();
    }

    property real textPart: 0.5
    readonly property real textWidth: Math.round(Math.max(120, Math.min((width - 10) * textPart, width - 130)))

    Rectangle {
        id: paper
        height: parent.height
        // The preview takes a part of the panel, or all of it.
        width: pane.preview && !pane.alone ? pane.textWidth : parent.width
        visible: !pane.alone
        enabled: visible // a hidden text gets no keys
        radius: 20
        color: Theme.surface
        // The side with the keyboard has an edge, if there are two.
        readonly property bool marked: pane.workspace.isSplit && pane.side.active
        border { width: Math.max(marked ? 1.5 : 1, Theme.outline); color: marked ? Qt.alpha(Theme.accent, 0.75) : Theme.line }

        EditorView {
            id: editor
            anchors { fill: parent; leftMargin: 7; rightMargin: 7; topMargin: 12; bottomMargin: 2 }
            Accessible.role: Accessible.EditableText
            Accessible.name: qsTr("Text of %1").arg(pane.side.document ? pane.side.document.name : "")
            focus: !pane.viewing && !pane.alone && !pane.away
            visible: !pane.viewing && !pane.away
            document: pane.side.document
            font { family: Settings.fontFamily; pixelSize: Settings.fontSize }
            wrap: Settings.wrap
            lineNumbers: Settings.lineNumbers
            smartMarkdown: Settings.smartMarkdown
            search: pane.side.search
            git: pane.side.git
            changeMarks: Settings.gitChanges
            addedColor: Theme.ok
            changedColor: Theme.accentInk
            deletedColor: Theme.danger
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
            NumberAnimation { id: foldFade; target: editor; property: "opacity"; from: 0.4; to: 1; duration: Theme.quick }
            onFolded: if (Theme.quick > 0) foldFade.restart()
            Connections {
                target: pane.workspace
                function onArrived(): void {
                    if (pane.side.active && pane.ready && Theme.quick > 0)
                        arrival.restart();
                }
            }
            onMenuWanted: at => {
                clicked.x = at.x;
                clicked.y = at.y;
                pane.menuWanted("edit", clicked);
            }
            Item { id: clicked; height: 20 }
            Keys.priority: Keys.AfterItem // Escape first goes back to one caret
            Loader {
                active: editor.shownChange >= 0
                Component.onCompleted: setSource("ChangePeek.qml", { editor: editor })
            }
            Loader {
                active: editor.cardLine >= 0
                Component.onCompleted: setSource("BlameCard.qml", { editor: editor })
            }
            Keys.onEscapePressed: event => {
                if (editor.shownChange >= 0 || editor.cardLine >= 0) {
                    editor.shownChange = -1;
                    editor.cardLine = -1;
                } else if (pane.side.document && pane.side.document.problem !== "")
                    pane.side.document.forgetProblem();
                else if (pane.side.search)
                    pane.side.search.close();
                else
                    event.accepted = false;
            }
        }
        Loader {
            id: viewer
            anchors.fill: parent
            active: pane.viewing
            focus: pane.viewing
            readonly property string page: pane.viewing ? pane.side.document.viewer.page : ""
            onPageChanged: show()
            Component.onCompleted: show()
            function show(): void {
                if (page !== "")
                    setSource(page, { pane: pane, document: pane.side.document, file: pane.side.document.viewer });
            }
            onLoaded: {
                if (pane.side.active && !pane.workspace.sidebarActive)
                    item.takeFocus();
            }
            Connections {
                target: pane.side
                function onChanged(): void { // the same kind of page for another file
                    if (viewer.page !== "" && viewer.item && viewer.item.document !== pane.side.document)
                        viewer.show();
                }
            }
        }
        Loader {
            readonly property bool wanted: pane.side.document !== null && pane.side.document.unused
                && pane.workspace.picker === null
            active: pane.ready && (wanted || opacity > 0)
            anchors { fill: parent; topMargin: findBar.active ? 70 : 12; bottomMargin: 56 }
            opacity: wanted && pane.ready ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.quick } }
            Component.onCompleted: setSource("StartHint.qml", { workspace: pane.workspace })
        }
        Loader {
            id: remotePanel
            anchors.fill: parent
            active: pane.away
            focus: pane.away
            Component.onCompleted: setSource("RemotePanel.qml", { document: Qt.binding(() => pane.side.document) })
            onLoaded: {
                if (pane.side.active && !pane.workspace.sidebarActive && pane.workspace.picker === null && pane.activeFocus)
                    item.forceActiveFocus();
            }
            onActiveChanged: {
                if (!active && pane.activeFocus)
                    pane.takeFocus();
            }
        }
        Loader {
            id: findBar
            anchors { top: parent.top; topMargin: 12; horizontalCenter: parent.horizontalCenter }
            active: pane.side.search !== null && pane.side.search.open
            Component.onCompleted: setSource("FindBar.qml", {
                width: Qt.binding(() => Math.min(560, paper.width - 24)),
                search: Qt.binding(() => pane.side.search)
            })
            onLoaded: item.closed.connect(() => pane.takeFocus())
        }
        Loader {
            id: problemBar
            anchors { top: parent.top; topMargin: findBar.active ? findBar.height + 20 : 12; horizontalCenter: parent.horizontalCenter }
            active: pane.side.document !== null && pane.side.document.problem !== ""
            Component.onCompleted: setSource("ProblemBar.qml", {
                document: Qt.binding(() => pane.side.document),
                most: Qt.binding(() => paper.width - 24)
            })
            onLoaded: {
                item.wanted.connect((line, column) => {
                    editor.forceActiveFocus();
                    editor.showPlace(line, column);
                    pane.side.document.forgetProblem();
                });
                item.closed.connect(() => {
                    pane.takeFocus();
                    pane.side.document.forgetProblem();
                });
            }
        }
        Loader { // appears just after the text
            id: statusBar
            anchors { bottom: parent.bottom; bottomMargin: 8; horizontalCenter: parent.horizontalCenter }
            active: pane.ready && !pane.viewing && !pane.away
            opacity: status === Loader.Ready ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.quick } }
            Component.onCompleted: setSource("StatusBar.qml", {
                document: Qt.binding(() => pane.side.document),
                weak: Qt.binding(() => pane.workspace.isSplit && !pane.side.active),
                editor: editor,
                room: Qt.binding(() => paper.width - 32),
                menuOpen: Qt.binding(() => pane.menuOpen),
                pointerNear: Qt.binding(() => pointer.hovered && pointer.point.position.y > paper.height - 76
                    && Math.abs(pointer.point.position.x - paper.width / 2) < statusBar.width / 2 + 40)
            })
            onLoaded: {
                item.languageWanted.connect(() => { pane.side.activate(); pane.workspace.pickLanguage(); });
                item.lineWanted.connect(() => { pane.side.activate(); pane.workspace.goToLine(); });
                item.menuWanted.connect((kind, opener) => { pane.side.activate(); pane.menuWanted(kind, opener); });
            }
        }
        HoverHandler { id: pointer }
        ScrollMark {
            anchors { right: parent.right; rightMargin: 3; top: parent.top; topMargin: 18; bottom: parent.bottom; bottomMargin: 18 }
            editor: editor
            opacity: pane.viewing ? 0 : 1
            enabled: !pane.viewing
        }

        Text {
            anchors.centerIn: parent
            visible: text !== ""
            text: pane.side.document ? pane.side.document.error : ""
            color: Theme.fgMuted
            font { family: Theme.font; pixelSize: 15 }
            textFormat: Text.PlainText
        }
    }

    Rectangle {
        id: previewPaper
        x: pane.alone ? 0 : pane.textWidth + 10
        width: parent.width - x
        height: parent.height
        visible: pane.preview !== null
        radius: 20
        color: Theme.surface
        readonly property bool marked: paper.marked && pane.alone
        border { width: Math.max(marked ? 1.5 : 1, Theme.outline); color: marked ? Qt.alpha(Theme.accent, 0.75) : Theme.line }

        Loader {
            id: previewPage
            anchors.fill: parent
            active: pane.preview !== null
            focus: pane.alone
            readonly property Preview wanted: pane.preview
            onWantedChanged: show()
            Component.onCompleted: show()
            function show(): void {
                if (wanted)
                    setSource(wanted.page, { pane: pane, document: pane.side.document, file: wanted });
            }
            onLoaded: {
                if (pane.alone && pane.side.active && !pane.workspace.sidebarActive)
                    item.takeFocus();
            }
            onActiveFocusChanged: if (pane.preview) pane.preview.focused = activeFocus
            Connections {
                target: pane.preview
                function onFocusWanted(): void { previewPage.item?.takeFocus(); }
            }
        }
    }
    Loader {
        active: pane.preview !== null && !pane.alone
        x: pane.textWidth
        width: 10
        height: parent.height
        Component.onCompleted: setSource("SplitGrip.qml", { label: qsTr("Width of the text") })
        property real before
        onLoaded: {
            item.value = Qt.binding(() => pane.textWidth);
            item.started.connect(() => before = pane.textWidth);
            item.moved.connect(by => pane.textPart = (before + by) / Math.max(1, pane.width - 10));
            item.reset.connect(() => pane.textPart = 0.5);
            item.stepped.connect(by => pane.textPart = Math.max(0.1, Math.min(0.9, pane.textPart + 0.02 * by)));
        }
    }
    // The side that the user moved last leads, and the other one follows.
    QtObject {
        id: sync
        readonly property bool on: pane.preview !== null && !pane.alone && pane.preview.syncs && Settings.syncScrolling
        property bool previewLeads: false
    }
    Connections {
        target: editor
        enabled: sync.on
        function onScrolledByUser(): void { sync.previewLeads = false; }
        function onTextInput(): void { sync.previewLeads = false; }
        function onScrolled(): void {
            if (!sync.previewLeads)
                pane.preview.showLine(editor.topLine);
        }
    }
    Connections {
        target: sync.on ? previewPage.item : null
        ignoreUnknownSignals: true
        function onScrolledByUser(): void { sync.previewLeads = true; }
        function onScrolled(): void {
            if (sync.previewLeads)
                editor.showLine(pane.preview.topLine);
        }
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
}
