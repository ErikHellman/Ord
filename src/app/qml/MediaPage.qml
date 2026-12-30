// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// A video or a sound, in place of the editor. Only the part that plays needs Qt Multimedia.
FocusScope {
    id: page

    required property Pane pane
    required property Document document
    required property MediaViewer file

    function takeFocus(): void {
        forceActiveFocus();
    }
    Keys.onPressed: event => event.accepted = player.item ? player.item.key(event) : false

    Loader {
        id: player
        anchors { fill: parent; margins: 2; bottomMargin: 44 }
        Component.onCompleted: setSource("MediaPlayerView.qml", { file: page.file, name: page.document.name })
        onStatusChanged: if (status === Loader.Error) missing.text = qsTr("To play this file, install Qt Multimedia (qt6-multimedia).")
    }
    PanelNotice { id: missing; text: "" }
    PageBar {
        pane: page.pane
        StatusItem { text: page.file.format; name: qsTr("Format"); pill: true }
        StatusItem { visible: text !== ""; text: player.item ? player.item.dimensions : ""; name: qsTr("Dimensions") }
        StatusItem { text: page.file.size; name: qsTr("Size") }
        StatusItem {
            visible: page.file.zoom > 1
            text: qsTr("%1 %").arg(Math.round(page.file.zoom * 100))
            name: qsTr("Fit the video")
            onClicked: page.file.fit()
        }
    }
}
