import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import QtMeet

Rectangle {
    id: tile
    required property var mediaChat
    property url localUrl
    signal openRequested()
    function urlForPlayback() { return mediaChat ? mediaChat.attachmentUrl(fileId) : localUrl }
    required property string fileId
    required property bool selected
    required property bool inView
    required property string fileName
    signal startPlayback()
    function openPlayer() {
        if (fileId) openRequested()
    }
    signal stopPlayback()
    color: "#11172a"
    radius: 9
    clip: true
    property bool settled:false
    readonly property bool active: visible && inView && (settled || selected) && !!fileId
    Timer {
        running: tile.visible && tile.inView && !!tile.fileId && !tile.settled
        interval:160
        onTriggered:tile.settled=true
    }
    onActiveChanged: if (!active) settled=false
    function stamp(ms) {
        const sec = Math.floor(ms / 1000)
        return Math.floor(sec / 60) + ":" + (sec % 60 < 10 ? "0" : "") + (sec % 60)
    }
    onFileIdChanged: { settled=false; poster.source = ""; loadCover.restart() }
    onInViewChanged: {
        if (inView) loadCover.restart()
        else if (selected) stopPlayback()
    }
    onVisibleChanged: if (visible) loadCover.restart()
    Timer {
        id: loadCover
        interval: 220
        running: true
        onTriggered: if (tile.mediaChat && tile.visible && tile.inView && tile.fileId && !tile.active)
                         poster.source = tile.mediaChat.videoPoster(tile.fileId)
    }
    Connections {
        target: tile.mediaChat
        function onPreviewReady(key, url) {
            if (key === tile.fileId) poster.source = url
        }
    }
    Image {
        id: poster
        anchors.fill: parent
        asynchronous: true
        fillMode: Image.PreserveAspectFit
        visible: !playback.active
    }
    Item {
        objectName: "openChatVideo"
        anchors.fill: parent
        anchors.bottomMargin: playback.active ? 40 : 0
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        TapHandler {
            acceptedModifiers: Qt.NoModifier
            onTapped: point => {
                if (point.position.y<42 && point.position.x>tile.width-85) return
                if (playback.item) playback.item.player.pause()
                tile.openPlayer()
            }
        }
    }
    ActionButton {
        objectName: "inlinePlay"
        enabled: !!tile.fileId
        anchors.centerIn: parent
        visible: !playback.active
        implicitHeight: 52
        cornerRadius: 26
        ink: "white"
        background: Rectangle { color: "#ba0e1220"; radius: 26 }
        glyph: "play"
        iconSize: 24
        hint: qsTr("Open video player")
        onClicked: tile.openPlayer()
    }
    Loader {
        id: playback
        active: tile.active
        anchors.fill: parent
        sourceComponent: Item {
            id: controls
            objectName: "inlinePlayer"
            // Clear the source before the output items detach. Otherwise Qt may
            // reopen the last loop iteration and seek during player teardown.
            Component.onDestruction: {
                media.stop()
                media.source=""
            }
            readonly property MediaPlayer player: media
            readonly property bool playing: media.playbackState === MediaPlayer.PlayingState
            function toggle() {
                if (media.error) {
                    media.source = ""
                    media.source = tile.urlForPlayback()
                }
                if (playing) media.pause()
                else {
                    if (media.mediaStatus === MediaPlayer.EndOfMedia) media.position = 0
                    media.play()
                }
            }
            MediaPlayer {
                id: media
                videoOutput: surface
                loops: MediaPlayer.Infinite
                audioOutput: AudioOutput { id: sound; muted:!tile.selected }
                Component.onCompleted: {
                    source = tile.urlForPlayback()
                    play()
                }
            }
            VideoSurface { id: surface; anchors.fill: parent }
            BusyIndicator {
                anchors.centerIn: parent
                running: media.mediaStatus === MediaPlayer.LoadingMedia || media.mediaStatus === MediaPlayer.StalledMedia
                visible: running
            }
            Label {
                visible: !!media.error
                anchors.centerIn: parent
                color: "white"
                text: qsTr("Can't play video · Tap to retry")
                font.pixelSize: 12
            }
            Rectangle {
                height: 40
                anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
                color: "#bd0a0f1b"
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 3
                    anchors.rightMargin: 3
                    spacing: 2
                    ActionButton {
                        objectName: "inlinePause"
                        implicitHeight: 32
                        kind: "quiet"
                        ink: "white"
                        glyph: controls.playing ? "pause" : "play"
                        hint: controls.playing ? qsTr("Pause") : qsTr("Play")
                        onClicked: controls.toggle()
                    }
                    ValueSlider {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 28
                        implicitWidth: 60
                        enabled: media.seekable
                        to: Math.max(1, media.duration)
                        value: media.position
                        onMoved: media.position = value
                    }
                    Label {
                        color: "white"
                        text: tile.stamp(media.position) + (tile.width >= 240 ? " / " + tile.stamp(media.duration) : "")
                        font.pixelSize: 11
                    }
                    ActionButton {
                        implicitHeight: 32
                        kind: "quiet"
                        ink: "white"
                        glyph: sound.muted ? "muted" : "speaker"
                        hint: sound.muted ? qsTr("Unmute") : qsTr("Mute")
                        onClicked: if (sound.muted) tile.startPlayback(); else tile.stopPlayback()
                    }
                }
            }
        }
    }
}
