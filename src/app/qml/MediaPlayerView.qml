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
    VideoOutput {
        id: screen
        anchors { fill: parent; margins: 14; bottomMargin: 66 }
        visible: player.hasVideo
        endOfStreamPolicy: VideoOutput.KeepLastFrame
        TapHandler { onTapped: bar.toggled() }
        Accessible.role: Accessible.Graphic
        Accessible.name: view.name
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
