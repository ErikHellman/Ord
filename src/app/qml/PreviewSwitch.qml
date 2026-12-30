// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// Text or preview, or both beside each other
Row {
    id: tools

    required property Document document
    required property Workspace workspace
    readonly property int mode: document.previewMode
    spacing: 8

    IconButton {
        visible: tools.mode !== Document.TextOnly
        anchors.verticalCenter: parent.verticalCenter
        icon: "columns"
        label: tools.mode === Document.Beside ? qsTr("Only the text") : qsTr("Beside the text")
        on: tools.mode === Document.Beside
        onClicked: tools.workspace.runCommand("preview-to-side")
    }
    Segments {
        label: qsTr("View")
        options: [qsTr("Text"), tools.document.previewName]
        current: tools.mode === Document.PreviewOnly ? 1 : tools.mode === Document.TextOnly ? 0 : -1
        onChosen: index => tools.workspace.showPreview(index === 1 ? Document.PreviewOnly : Document.TextOnly)
    }
}
