// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// A picture, in place of the editor.
FocusScope {
    id: page

    required property Pane pane
    required property Document document
    required property PictureViewer file

    function takeFocus(): void {
        view.forceActiveFocus();
    }

    PictureView {
        id: view
        anchors { fill: parent; margins: 2 }
        focus: true
        clip: true
        inset: 40
        picture: page.file.picture
        light: Theme.surface2
        dark: Theme.surface3
        opacity: page.file.picture.ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        Accessible.role: Accessible.Graphic
        Accessible.name: page.document.name
        Accessible.description: page.file.picture.dimensions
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
    Rectangle {
        anchors { bottom: parent.bottom; bottomMargin: 8; horizontalCenter: parent.horizontalCenter }
        width: row.width + 8
        height: 28
        radius: 14
        color: Theme.surface2
        border.color: Theme.line
        visible: page.file.picture.ready
        opacity: page.pane.workspace.isSplit && !page.pane.side.active ? 0.35 : 1
        Row {
            id: row
            x: 4
            anchors.verticalCenter: parent.verticalCenter
            StatusItem { text: page.file.format; name: qsTr("Format"); pill: true }
            StatusItem { text: page.file.picture.dimensions; name: qsTr("Size in pixels") }
            StatusItem {
                visible: page.width > 420
                text: page.file.size
                name: qsTr("Size")
            }
            StatusItem {
                text: view.zoomText
                name: qsTr("Fit the picture")
                onClicked: view.fit()
            }
        }
    }
}
