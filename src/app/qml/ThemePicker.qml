// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

// The pointer or the keyboard on a theme shows it in all windows. A click keeps it.
Row {
    id: picker

    property string kept
    property string shown: kept
    readonly property var themes: swatchInfo.themes()
    readonly property bool active: Window.active

    Component.onCompleted: kept = Settings.theme
    Component.onDestruction: back()
    onActiveChanged: active ? kept = Settings.theme : back()
    function look(theme: string): void {
        shown = theme;
        if (Settings.theme !== theme)
            Settings.previewTheme(theme);
    }
    function back(): void {
        if (kept !== "")
            look(kept);
    }
    function keep(theme: string): void {
        kept = theme;
        shown = theme;
        Settings.theme = theme;
    }

    spacing: 12
    ThemeSwatch { id: swatchInfo; visible: false }

    Repeater {
        model: picker.themes
        Item {
            id: entry
            required property string modelData
            readonly property bool chosen: picker.kept === modelData
            width: (picker.width - 60) / 6
            height: 84
            activeFocusOnTab: chosen
            onActiveFocusChanged: activeFocus ? picker.look(modelData) : picker.back()
            Keys.onLeftPressed: sibling(-1)
            Keys.onRightPressed: sibling(1)
            Keys.onSpacePressed: picker.keep(modelData)
            Keys.onReturnPressed: picker.keep(modelData)
            function sibling(step: int): void {
                const items = picker.children.filter(item => item.modelData !== undefined);
                const next = items[items.indexOf(entry) + step];
                if (next)
                    next.forceActiveFocus();
            }

            Rectangle {
                anchors { fill: picture; margins: -4 }
                radius: 16
                color: "transparent"
                border { width: entry.chosen ? 2.5 : 2; color: entry.chosen ? Theme.focus : Theme.fgMuted }
                opacity: entry.chosen ? 1 : hover.hovered || entry.activeFocus ? 0.5 : 0
                scale: picture.scale
                Behavior on opacity { NumberAnimation { duration: Theme.quick } }
            }
            ThemeSwatch {
                id: picture
                width: parent.width
                height: 60
                theme: entry.modelData
                scale: hover.hovered || entry.activeFocus ? 1.04 : 1
                Behavior on scale { NumberAnimation { duration: Theme.quickMove; easing.type: Easing.OutCubic } }
            }
            Text {
                anchors { top: picture.bottom; topMargin: 8; horizontalCenter: parent.horizontalCenter }
                text: swatchInfo.titleOf(entry.modelData)
                color: entry.chosen ? Theme.fg : Theme.fgMuted
                font { family: Theme.font; pixelSize: 12; weight: entry.chosen ? Font.ExtraBold : Font.DemiBold }
                textFormat: Text.PlainText
            }
            HoverHandler {
                id: hover
                onHoveredChanged: hovered ? picker.look(entry.modelData) : picker.shown === entry.modelData && picker.back()
            }
            TapHandler { onTapped: picker.keep(entry.modelData) }
            Accessible.role: Accessible.RadioButton
            Accessible.name: swatchInfo.titleOf(modelData)
            Accessible.checked: chosen
            Accessible.onPressAction: picker.keep(modelData)
        }
    }
}
