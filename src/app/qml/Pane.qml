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
    signal menuWanted(string kind, Item opener)

    onActiveFocusChanged: if (activeFocus) side.activate()

    Component.onCompleted: side.editor = editor

    // The keyboard goes to the text, or to what shows in its place.
    function takeFocus(): void {
        forceActiveFocus();
        if (viewing && viewer.item)
            viewer.item.takeFocus();
        else
            editor.forceActiveFocus();
    }

    Rectangle {
        id: paper
        anchors.fill: parent
        radius: 20
        color: Theme.surface
        // The side with the keyboard has an edge, if there are two.
        readonly property bool marked: pane.workspace.isSplit && pane.side.active
        border { width: marked ? 1.5 : 1; color: marked ? Qt.alpha(Theme.accent, 0.75) : Theme.line }

        EditorView {
            id: editor
            anchors { fill: parent; leftMargin: 7; rightMargin: 7; topMargin: 12; bottomMargin: 2 }
            focus: !pane.viewing
            visible: !pane.viewing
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
            Keys.onEscapePressed: {
                if (editor.shownChange >= 0 || editor.cardLine >= 0) {
                    editor.shownChange = -1;
                    editor.cardLine = -1;
                } else if (pane.side.document && pane.side.document.problem !== "")
                    pane.side.document.forgetProblem();
                else if (pane.side.search)
                    pane.side.search.close();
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
            active: pane.ready && !pane.viewing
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
}
