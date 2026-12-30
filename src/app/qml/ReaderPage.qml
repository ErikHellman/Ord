// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// A Markdown text, a calendar, a mail or an RTF text as a page
FocusScope {
    id: page

    required property Pane pane
    required property Document document
    required property PagePreview file
    signal scrolled
    signal scrolledByUser

    function takeFocus(): void {
        view.forceActiveFocus();
    }
    Binding { target: page.file; property: "remotePictures"; value: Settings.remotePictures }

    PageView {
        id: view
        anchors { fill: parent; topMargin: notice.visible ? 48 : 2; bottomMargin: 2; leftMargin: 2; rightMargin: 2 }
        focus: true
        clip: true
        page: page.file
        textSize: 15 * Settings.zoom
        codeFont: Settings.fontFamily
        codeSize: 13 * Settings.zoom
        columnWidth: Settings.previewWidth
        onScrolled: page.scrolled()
        onScrolledByUser: page.scrolledByUser()
        onLinkOpened: target => {
            if (!target.startsWith("#") || !view.showAnchor(target.slice(1)))
                page.pane.workspace.followLink(target);
        }
        onMenuWanted: at => {
            clicked.x = at.x;
            clicked.y = at.y;
            page.pane.side.activate();
            page.file.setMenuLink(view.link);
            page.pane.menuWanted("preview-page", clicked);
        }
        Item { id: clicked; height: 20 }
        Item {
            x: view.linkArea.x
            y: view.linkArea.y
            width: 1
            height: view.linkArea.height
            Tip { shown: view.link !== ""; text: view.link }
        }
        Accessible.role: Accessible.Document
        Accessible.name: qsTr("Preview of %1").arg(page.document.name)

        IconButton {
            id: copyButton
            property bool done: false
            visible: view.codeArea.width > 0
            x: view.codeArea.right - width - 8
            y: Math.max(8, view.codeArea.top + 8)
            icon: done ? "check" : "copy"
            label: qsTr("Copy the code")
            on: done
            onClicked: {
                view.copyCode();
                done = true;
                again.restart();
            }
            onYChanged: done = false
            Timer { id: again; interval: 1200; onTriggered: copyButton.done = false }
        }
    }
    Rectangle {
        visible: view.diagramZoom > 0
        x: view.x + copyButton.x - width - 6
        y: view.y + copyButton.y
        width: zooms.width
        height: 28
        radius: 14
        color: Theme.surface2
        Row {
            id: zooms
            IconButton { glyph: "\u2212"; label: qsTr("Smaller"); onClicked: view.zoomDiagram(-1) }
            IconButton { width: 48; glyph: view.diagramZoom + " %"; label: qsTr("Show the whole diagram"); onClicked: view.zoomDiagram(0) }
            IconButton { glyph: "+"; label: qsTr("Larger"); onClicked: view.zoomDiagram(1) }
        }
    }
    Rectangle {
        id: notice
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 10 }
        width: Math.min(parts.width + 20, page.width - 24)
        height: 34
        radius: 12
        clip: true
        visible: page.file.asksForPictures
        color: Theme.accentSoft
        Row {
            id: parts
            x: 12
            height: parent.height
            spacing: 8
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: page.width > 520 ? qsTr("Pictures from elsewhere are not loaded. A server could see that you read this.") : qsTr("Pictures are not loaded.")
                color: Theme.fg
                font { family: Theme.font; pixelSize: 13 }
                textFormat: Text.PlainText
            }
            PushButton {
                anchors.verticalCenter: parent.verticalCenter
                height: 26
                text: qsTr("Load")
                onClicked: page.file.showPictures()
            }
            IconButton {
                anchors.verticalCenter: parent.verticalCenter
                width: 24
                height: 24
                icon: "close"
                label: qsTr("Close")
                onClicked: page.file.forgetPictures()
            }
        }
        Accessible.role: Accessible.AlertMessage
        Accessible.name: qsTr("Pictures from elsewhere are not loaded.")
    }
    ScrollMark {
        anchors { right: parent.right; rightMargin: 3; top: parent.top; topMargin: 18; bottom: parent.bottom; bottomMargin: 18 }
        editor: view
    }
}
