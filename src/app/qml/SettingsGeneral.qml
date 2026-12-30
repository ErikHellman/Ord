// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import Ord

Flickable {
    id: page

    signal privacyWanted
    signal menuWanted(Item opener, var choices, var then)

    function showPrivacy(): void {
        contentY = Math.max(0, Math.min(privacy.y - 10, contentHeight - height));
    }

    contentHeight: all.height + 36
    boundsBehavior: Flickable.StopAtBounds
    clip: true
    // The control with the keyboard stays visible.
    readonly property Item focused: Window.activeFocusItem
    onFocusedChanged: {
        let item = focused;
        while (item && item !== all)
            item = item.parent;
        if (!item || !visible)
            return;
        const top = focused.mapToItem(all, 0, 0).y;
        contentY = Math.max(0, Math.max(top + focused.height + 50 - height, Math.min(contentY, top - 30)));
    }

    component Section: Text {
        topPadding: 22
        bottomPadding: 4
        color: Theme.accentInk
        font { family: Theme.font; pixelSize: 12; weight: Font.ExtraBold }
        textFormat: Text.PlainText
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }
    component Hairline: Rectangle { width: parent.width; height: 1; color: Theme.line }
    component Choice: Rectangle {
        id: choice
        property string text
        property string family: Theme.font
        signal clicked
        width: Math.min(260, words.implicitWidth + 40)
        height: 30
        radius: 15
        color: tap.pressed || hover.hovered ? Theme.surface3 : Theme.surface2
        border { width: activeFocus ? 2 : 0; color: Theme.focus }
        activeFocusOnTab: true
        Keys.onSpacePressed: clicked()
        Keys.onReturnPressed: clicked()
        Keys.onDownPressed: clicked()
        Text {
            id: words
            anchors { left: parent.left; leftMargin: 13; right: parent.right; rightMargin: 27; verticalCenter: parent.verticalCenter }
            text: choice.text
            elide: Text.ElideRight
            color: Theme.fg
            font { family: choice.family; pixelSize: 13; weight: Font.DemiBold }
            textFormat: Text.PlainText
        }
        Icon {
            anchors { right: parent.right; rightMargin: 11; verticalCenter: parent.verticalCenter }
            width: 12; height: 12
            name: "chevron-down"
            color: Theme.fgMuted
        }
        HoverHandler { id: hover }
        TapHandler { id: tap; onTapped: choice.clicked() }
        Accessible.role: Accessible.ButtonMenu
        Accessible.name: text
        Accessible.onPressAction: clicked()
    }

    Column {
        id: all
        x: 28
        width: page.width - 56

        Section { text: qsTr("Appearance") }
        Item { width: 1; height: 8 }
        ThemePicker { width: parent.width }
        SettingRow {
            title: qsTr("Light or dark")
            Segments {
                label: qsTr("Light or dark")
                options: [qsTr("System"), qsTr("Light"), qsTr("Dark")]
                current: Settings.appearance
                onChosen: index => Settings.appearance = index
            }
        }
        SettingRow {
            title: qsTr("Translucent window")
            note: qsTr("If your desktop can blur what is behind it. High contrast turns this off.")
            SwitchButton { label: qsTr("Translucent window"); on: Settings.translucent; onToggled: on => Settings.translucent = on }
        }
        SettingRow {
            title: qsTr("Title bar")
            note: qsTr("For windows that you open from now on. Some desktops have no title bar of their own.")
            Segments {
                label: qsTr("Title bar")
                options: ["Ord", qsTr("System")]
                current: Settings.systemTitleBar ? 1 : 0
                onChosen: index => Settings.systemTitleBar = index === 1
            }
        }

        Hairline {}
        Section { text: qsTr("Editor") }
        SettingRow {
            title: qsTr("Font")
            Choice {
                id: font
                text: Settings.titleOfFont(Settings.fontFamily)
                family: Settings.fontFamily
                onClicked: {
                    const families = Settings.monospacedFonts();
                    page.menuWanted(font, families.map(family => ({
                        label: Settings.titleOfFont(family), font: family, checked: family === Settings.fontFamily
                    })), index => Settings.fontFamily = families[index]);
                }
            }
        }
        Rectangle { // a line of code in this font
            width: parent.width
            height: sample.height + 22
            radius: 10
            color: Theme.currentLine
            border { color: Theme.line; width: Theme.outline }
            clip: true
            Row {
                id: sample
                anchors { left: parent.left; leftMargin: 14; verticalCenter: parent.verticalCenter }
                Repeater {
                    model: [[0, "if "], [-1, "(jars "], [6, "!= "], [2, "0"], [-1, ") "], [4, "open"], [-1, "("], [1, "\"honey\""], [-1, "); "], [3, "// O0 l1"]]
                    Text {
                        required property var modelData
                        text: modelData[1]
                        color: modelData[0] < 0 ? Theme.fg : Theme.syntax[modelData[0]]
                        font { family: Settings.fontFamily; pixelSize: Math.round(Settings.fontSize) }
                        textFormat: Text.PlainText
                    }
                }
            }
        }
        SettingRow {
            title: qsTr("Preview width")
            Segments {
                label: qsTr("Preview width")
                options: [qsTr("Standard"), qsTr("Wide"), qsTr("Full")]
                current: Settings.previewWidth
                onChosen: index => Settings.previewWidth = index
            }
        }
        SettingRow {
            title: qsTr("Text size")
            Row {
                spacing: 6
                IconButton { glyph: "−"; label: qsTr("Smaller text"); onClicked: Settings.zoomBy(1 / 1.1) }
                Text {
                    // For screen readers
                    readonly property int value: Math.round(Settings.zoom * 100)
                    readonly property int minimumValue: 60
                    readonly property int maximumValue: 300
                    width: 46
                    height: 28
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("%1%").arg(Math.round(Settings.zoom * 100))
                    color: Theme.fg
                    font { family: Theme.font; pixelSize: 13; weight: Font.Bold; features: { "tnum": 1 } }
                    TapHandler { onTapped: Settings.zoom = 1 }
                    activeFocusOnTab: true
                    Keys.onLeftPressed: Settings.zoomBy(1 / 1.1)
                    Keys.onRightPressed: Settings.zoomBy(1.1)
                    Accessible.role: Accessible.Slider
                    Accessible.name: qsTr("Text size")
                    Accessible.onIncreaseAction: Settings.zoomBy(1.1)
                    Accessible.onDecreaseAction: Settings.zoomBy(1 / 1.1)
                    Rectangle {
                        anchors { fill: parent; topMargin: 2; bottomMargin: 2 }
                        radius: 12
                        color: "transparent"
                        border { width: parent.activeFocus ? 2 : 0; color: Theme.focus }
                    }
                }
                IconButton { glyph: "+"; label: qsTr("Bigger text"); onClicked: Settings.zoomBy(1.1) }
            }
        }
        SettingRow {
            title: qsTr("Wrap lines")
            SwitchButton { label: qsTr("Wrap lines"); on: Settings.wrap; onToggled: on => Settings.wrap = on }
        }
        SettingRow {
            title: qsTr("Line numbers")
            SwitchButton { label: qsTr("Line numbers"); on: Settings.lineNumbers; onToggled: on => Settings.lineNumbers = on }
        }
        SettingRow {
            title: qsTr("Indentation")
            note: qsTr("For new texts. A file that has an indentation keeps it.")
            Segments {
                readonly property var widths: [0, 2, 4, 8]
                label: qsTr("Indentation")
                options: [qsTr("Tabs"), qsTr("2 spaces"), "4", "8"]
                current: widths.indexOf(Settings.spaces)
                onChosen: index => Settings.spaces = widths[index]
            }
        }
        SettingRow {
            title: qsTr("Smart Markdown")
            note: qsTr("Continues lists, and makes links of addresses that you paste on a selection.")
            SwitchButton { label: qsTr("Smart Markdown"); on: Settings.smartMarkdown; onToggled: on => Settings.smartMarkdown = on }
        }
        SettingRow {
            title: qsTr("Git changes")
            note: qsTr("Marks beside the lines and the files that differ from the last commit.")
            SwitchButton { label: qsTr("Git changes"); on: Settings.gitChanges; onToggled: on => Settings.gitChanges = on }
        }
        SettingRow {
            title: qsTr("Reopen at launch")
            note: [qsTr("With unsaved text, in all windows."), qsTr("Ord asks about unsaved text when you quit."), qsTr("Ord starts empty, and asks about unsaved text when you quit.")][Settings.reopen]
            Segments {
                label: qsTr("Reopen at launch")
                options: [qsTr("All tabs"), qsTr("Last one"), qsTr("Nothing")]
                current: Settings.reopen
                onChosen: index => Settings.reopen = index
            }
        }
        SettingRow {
            title: qsTr("Reopen subfolders")
            note: qsTr("A folder opens with the subfolders that were open the last time.")
            SwitchButton { label: qsTr("Reopen subfolders"); on: Settings.reopenSubfolders; onToggled: on => Settings.reopenSubfolders = on }
        }

        Hairline {}
        Section { text: qsTr("Motion") }
        SettingRow {
            title: qsTr("Motion")
            Segments {
                label: qsTr("Motion")
                options: [qsTr("System"), qsTr("Full"), qsTr("Reduced"), qsTr("Off")]
                current: Settings.motion
                onChosen: index => Settings.motion = index
            }
        }
        SettingRow {
            title: qsTr("Typing animations")
            note: qsTr("The caret glides, brackets pulse, and new colors fade in.")
            SwitchButton { label: qsTr("Typing animations"); on: Settings.typingAnimations; onToggled: on => Settings.typingAnimations = on }
        }

        Hairline {}
        Section { text: qsTr("Default app") }
        DefaultApps { width: parent.width }

        Hairline {}
        Section { id: privacy; text: qsTr("Privacy") }
        SettingRow {
            visible: Telemetry.available
            title: qsTr("Crash reports")
            note: qsTr("Where in Ord a crash or a freeze happened. Never your text.")
            SwitchButton { label: qsTr("Crash reports"); on: Settings.crashReports; onToggled: on => Settings.crashReports = on }
        }
        SettingRow {
            visible: Telemetry.available
            title: qsTr("Usage counts")
            note: qsTr("Which features are used, and searches in the help. Never your text or the names of your files.")
            SwitchButton { label: qsTr("Usage counts"); on: Settings.usageCounts; onToggled: on => Settings.usageCounts = on }
        }
        SettingRow {
            id: random
            visible: Telemetry.available
            title: qsTr("Random number")
            note: random.renewed ? qsTr("Ord has a new number now.") : qsTr("It tells installations apart, and nothing about you.")
            property bool renewed: false
            PushButton { text: qsTr("New Number"); onClicked: { Telemetry.renew(); random.renewed = true } }
        }
        SettingRow {
            visible: !Telemetry.available
            title: qsTr("This build of Ord sends nothing")
            note: qsTr("No crash reports, no usage counts, no accounts.")
        }
        SettingRow {
            title: qsTr("Everything that Ord can send")
            PushButton { text: qsTr("Read the List"); onClicked: page.privacyWanted() }
        }
        SettingRow {
            title: qsTr("Pictures from elsewhere in previews")
            note: qsTr("A server can see that you opened the file.")
            Segments {
                label: qsTr("Pictures from elsewhere in previews")
                options: [qsTr("Ask"), qsTr("Never"), qsTr("Always")]
                current: Settings.remotePictures
                onChosen: index => Settings.remotePictures = index
            }
        }
    }
    ScrollThumb { parent: page; list: page }
}
