// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// An SVG text as a picture
FocusScope {
    id: page

    required property Pane pane
    required property Document document
    required property DrawingPreview file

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
        Accessible.role: Accessible.Graphic
        Accessible.name: page.document.name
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
    Text {
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: page.file.picture.ready ? 14 : page.height / 2 - 20 }
        text: page.file.error
        visible: text !== ""
        color: Theme.fgMuted
        font { family: Theme.font; pixelSize: 14 }
        textFormat: Text.PlainText
    }
    PageBar {
        pane: page.pane
        StatusItem { text: "SVG"; name: qsTr("Format"); pill: true }
        StatusItem { visible: text !== ""; text: page.file.picture.dimensions; name: qsTr("Size") }
        StatusItem {
            visible: text !== ""
            text: view.zoomText
            name: qsTr("Fit the picture")
            onClicked: view.fit()
        }
    }
}
