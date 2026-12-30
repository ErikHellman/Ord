// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The pages of a PDF, or of a document that became one, in place of the editor.
FocusScope {
    id: page

    required property Pane pane
    required property Document document
    required property PdfViewer file

    function takeFocus(): void {
        if (lock.item)
            lock.item.takeFocus();
        else
            view.forceActiveFocus();
    }

    PdfView {
        id: view
        anchors { fill: parent; margins: 2 }
        focus: true
        clip: true
        viewer: page.file
        bottomInset: 44
        lineColor: Theme.line
        selectionColor: Qt.rgba(0.25, 0.5, 1, 0.3)
        matchColor: Qt.rgba(1, 0.8, 0.1, 0.35)
        currentMatchColor: Qt.rgba(1, 0.5, 0, 0.5)
        visible: page.file.ready
        opacity: page.file.ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        onScrolledByUser: bar.rest()
        onLinkOpened: target => page.pane.workspace.followLink(target)
        onCopyRefused: refusal.show()
        Keys.onEscapePressed: page.file.find.close()
        Item {
            x: view.linkArea.x
            y: view.linkArea.y
            width: 1
            height: view.linkArea.height
            Tip { shown: view.link !== ""; text: view.link }
        }
        Speaker { text: page.file.ready ? qsTr("Page %1 of %2").arg(page.file.number).arg(page.file.pages) : "" }
        Accessible.role: Accessible.Document
        Accessible.name: page.document.name
        Accessible.description: qsTr("Page %1 of %2").arg(page.file.number).arg(page.file.pages)
        PinchHandler {
            target: null
            property real before: 1
            onActiveChanged: before = 1
            onActiveScaleChanged: {
                view.zoomAt(centroid.position, activeScale / before);
                before = activeScale;
            }
        }
    }
    Loader {
        id: findBar
        anchors { top: parent.top; topMargin: 12; horizontalCenter: parent.horizontalCenter }
        active: page.file.find.open
        Component.onCompleted: setSource("FindBar.qml", {
            width: Qt.binding(() => Math.min(560, page.width - 24)),
            search: page.file.find
        })
        onLoaded: item.closed.connect(() => page.takeFocus())
    }
    ScrollMark {
        anchors { right: parent.right; rightMargin: 3; top: parent.top; topMargin: 18; bottom: parent.bottom; bottomMargin: 18 }
        editor: view
        visible: page.file.ready && part < 1
    }
    PanelNotice {
        id: refusal
        function show(): void { text = qsTr("This file does not permit copying."); gone.restart(); }
        text: ""
        Timer { id: gone; interval: 4000; onTriggered: refusal.text = "" }
    }

    Loader {
        id: lock
        anchors.centerIn: parent
        active: page.file.locked
        onLoaded: if (page.pane.side.active) item.takeFocus()
        sourceComponent: Column {
            id: panel
            spacing: 10
            function takeFocus(): void { password.takeFocus(); }
            Icon { anchors.horizontalCenter: parent.horizontalCenter; width: 40; height: 40; name: "lock"; thickness: 1; color: Theme.fgMuted }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("This file is locked")
                color: Theme.fg
                font { family: Theme.font; pixelSize: 18; weight: Font.Bold }
                textFormat: Text.PlainText
            }
            Text {
                width: Math.min(360, page.width - 40)
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Type its password to read it. Ord does not keep the password.")
                color: Theme.fgMuted
                font { family: Theme.font; pixelSize: 13 }
                textFormat: Text.PlainText
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8
                Field {
                    id: password
                    width: 220
                    height: 32
                    hint: qsTr("Password")
                    input.echoMode: TextInput.Password
                    onSubmitted: open.clicked()
                }
                PushButton {
                    id: open
                    height: 32
                    text: qsTr("Open")
                    enabled: !page.file.busy
                    onClicked: page.file.unlock(password.text)
                }
            }
            Text {
                width: panel.width // always there, so that nothing moves
                height: 20
                horizontalAlignment: Text.AlignHCenter
                text: page.file.wrongPassword && !page.file.busy ? qsTr("This password is not right.") : ""
                color: Theme.danger
                font { family: Theme.font; pixelSize: 13 }
                textFormat: Text.PlainText
                onTextChanged: if (text !== "") { password.text = ""; password.takeFocus(); }
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
    }
    Column {
        anchors.centerIn: parent
        spacing: 8
        visible: page.file.trouble !== ""
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("“%1” cannot show").arg(page.document.name)
            color: Theme.fg
            font { family: Theme.font; pixelSize: 18; weight: Font.Bold }
            textFormat: Text.PlainText
        }
        Text {
            width: Math.min(420, page.width - 40)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: page.file.trouble
            color: Theme.fgMuted
            font { family: Theme.font; pixelSize: 13 }
            textFormat: Text.PlainText
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        PushButton {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: page.file.office
            text: qsTr("Open in Another App")
            onClicked: page.pane.workspace.openInOtherApp()
        }
    }
    Text { // LibreOffice takes a moment
        anchors.centerIn: parent
        text: qsTr("Reading the document…")
        color: Theme.fgMuted
        font { family: Theme.font; pixelSize: 13 }
        visible: page.file.busy && !page.file.ready && !page.file.locked
        opacity: 0
        SequentialAnimation on opacity {
            running: true
            PauseAnimation { duration: 400 }
            NumberAnimation { to: 1; duration: Theme.quick }
        }
    }
    PageBar {
        id: bar
        pane: page.pane
        visible: page.file.ready
        StatusItem { text: page.file.format; name: qsTr("Format"); pill: true }
        StatusItem {
            text: qsTr("Page %1 of %2").arg(page.file.number).arg(page.file.pages)
            name: qsTr("Go to page")
            roomFor: widest.width
            onClicked: { page.pane.side.activate(); page.pane.workspace.goToLine(); }
            TextMetrics { id: widest; font { family: Theme.font; pixelSize: 12; weight: Font.DemiBold } text: qsTr("Page %1 of %2").arg(page.file.pages).arg(page.file.pages) }
        }
        StatusItem { visible: page.width > 420; text: page.file.size; name: qsTr("Size") }
        StatusItem { text: view.zoomText; name: qsTr("As wide as the window"); onClicked: view.fit() }
    }
}
