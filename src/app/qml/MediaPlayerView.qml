// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
import QtQuick
import QtMultimedia
import Ord

// Loads Qt Multimedia, so nothing else may use it.
Item {
    id: view

    required property MediaViewer file
    required property string name
    readonly property string dimensions: {
        const size = player.hasVideo ? player.metaData.value(MediaMetaData.Resolution) : undefined;
        return size && size.width > 0 ? size.width + " × " + size.height : "";
    }

    function key(event): bool {
        return bar.key(event);
    }

    MediaPlayer {
        id: player
        property bool known: false
        source: view.file.source
        videoOutput: screen
        audioOutput: AudioOutput { id: speaker }
        onErrorOccurred: if (!known) view.file.giveUp()
        onMediaStatusChanged: {
            if (mediaStatus === MediaPlayer.LoadedMedia && !known) {
                known = true;
                if (!hasVideo && !hasAudio)
                    view.file.giveUp();
                else if (hasVideo)
                    pause(); // shows the first picture
            }
        }
    }
    Connections {
        target: view.file
        property int seen: view.file.version
        function onChanged(): void {
            if (seen === view.file.version)
                return;
            seen = view.file.version;
            player.stop();
            player.known = false;
            player.source = "";
            player.source = view.file.source;
        }
    }
    Item {
        id: room
        anchors { fill: parent; margins: 14; bottomMargin: 66 }
        visible: player.hasVideo
        clip: view.file.zoom > 1

        // How large the picture is without zoom
        readonly property size fitted: {
            const from = screen.sourceRect;
            if (!player.hasVideo || from.width <= 0 || from.height <= 0)
                return Qt.size(0, 0);
            const by = Math.min(width / from.width, height / from.height);
            return Qt.size(from.width * by, from.height * by);
        }
        function tell(): void {
            view.file.setRoom(Qt.size(width, height), fitted);
        }
        function fromMiddle(point): point {
            return Qt.point(point.x - width / 2, point.y - height / 2);
        }
        onFittedChanged: tell()
        onWidthChanged: tell()
        onHeightChanged: tell()

        VideoOutput {
            id: screen
            width: room.width * view.file.zoom
            height: room.height * view.file.zoom
            x: (room.width - width) / 2 + view.file.offset.x
            y: (room.height - height) / 2 + view.file.offset.y
            endOfStreamPolicy: VideoOutput.KeepLastFrame
            Accessible.role: Accessible.Graphic
            Accessible.name: view.name
        }
        TapHandler {
            onTapped: bar.toggled()
            onDoubleTapped: view.file.fit() // two taps leave it playing or not, as before
        }
        DragHandler {
            target: null
            enabled: view.file.zoom > 1
            cursorShape: Qt.ClosedHandCursor
            property point before
            onActiveChanged: before = Qt.point(0, 0)
            onActiveTranslationChanged: {
                view.file.moveBy(Qt.point(activeTranslation.x - before.x, activeTranslation.y - before.y));
                before = Qt.point(activeTranslation.x, activeTranslation.y);
            }
        }
        PinchHandler {
            target: null
            property real before: 1
            onActiveChanged: before = 1
            onActiveScaleChanged: {
                view.file.zoomAt(room.fromMiddle(centroid.position), activeScale / before);
                before = activeScale;
            }
        }
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            acceptedModifiers: Qt.ControlModifier
            onWheel: event => view.file.zoomAt(room.fromMiddle(point.position), Math.pow(1.1, event.angleDelta.y / 120))
        }
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            acceptedModifiers: Qt.NoModifier
            enabled: view.file.zoom > 1
            onWheel: event => view.file.moveBy(Qt.point(event.angleDelta.x / 2, event.angleDelta.y / 2))
        }
    }
    Column {
        anchors { centerIn: parent; verticalCenterOffset: -30 }
        spacing: 12
        visible: player.known && !player.hasVideo
        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 56
            height: 56
            name: "sound"
            thickness: 1
            color: Theme.fgMuted
        }
        Text {
            readonly property string title: player.metaData.stringValue(MediaMetaData.Title)
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(implicitWidth, view.width - 40)
            elide: Text.ElideMiddle
            text: title !== "" ? title : view.name
            color: Theme.fg
            font { family: Theme.font; pixelSize: 18; weight: Font.Bold }
            textFormat: Text.PlainText
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(implicitWidth, view.width - 40)
            elide: Text.ElideRight
            text: [player.metaData.stringValue(MediaMetaData.ContributingArtist), player.metaData.stringValue(MediaMetaData.AlbumTitle)].filter(part => part !== "").join(" · ")
            visible: text !== ""
            color: Theme.fgMuted
            font { family: Theme.font; pixelSize: 13 }
            textFormat: Text.PlainText
        }
    }
    PlayBar {
        id: bar
        anchors { bottom: parent.bottom; bottomMargin: 10; horizontalCenter: parent.horizontalCenter }
        width: Math.min(560, parent.width - 28)
        opacity: player.known ? 1 : 0
        playing: player.playing
        duration: player.duration
        position: player.position
        canSeek: player.seekable
        canMute: player.hasAudio
        muted: speaker.muted
        onToggled: {
            if (player.playing)
                player.pause();
            else
                player.play();
        }
        onMoved: to => player.position = to
        onMuteToggled: speaker.muted = !speaker.muted
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
    }
}
