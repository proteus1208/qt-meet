import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import QtMeet
import "../theme"

RowLayout {
    id: root
    required property var mediaChat
    property url localUrl
    required property string fileId
    required property bool selected
    property bool note:false
    property bool failed:false
    onSelectedChanged: failed=false
    Connections {
        target: root.mediaChat
        function onPreviewReady(key,url) {
            if (!root.note || key!=="voice:"+root.fileId || !root.selected) return
            if (!url.toString()) { root.stop(); root.failed=true }
            else if (root.media) { root.media.source=url; root.media.play() }
        }
    }
    signal start()
    signal stop()
    readonly property var media: playback.item
    readonly property bool playing: !!media && media.playbackState === MediaPlayer.PlayingState
    spacing: 6
    Loader {
        id: playback
        visible: false
        active: root.selected && root.visible && !!root.fileId
        sourceComponent: MediaPlayer {
            objectName: "voicePlayback"
            audioOutput: AudioOutput {}
            Component.onCompleted: {
                source=!root.mediaChat ? root.localUrl : root.note ? root.mediaChat.voiceNote(root.fileId) : root.mediaChat.attachmentUrl(root.fileId)
                if (source.toString()) play()
            }
            onMediaStatusChanged: if (mediaStatus === MediaPlayer.EndOfMedia) root.stop()
        }
    }
    ActionButton {
        objectName: "voicePlay"
        readonly property var player:root.media
        readonly property real mediaDuration: root.media ? root.media.duration : 0
        glyph: root.playing ? "pause" : "play"
        kind: "selected"
        hint: root.playing ? qsTr("Pause") : qsTr("Play voice message")
        onClicked: {
            if (!root.media) root.start()
            else if (root.media.error) root.stop()
            else if (root.playing) root.media.pause()
            else root.media.play()
        }
    }
    ValueSlider {
        Layout.fillWidth: true
        Layout.minimumWidth: 40
        Layout.preferredWidth: 100
        enabled: !!root.media && root.media.seekable
        from: 0
        to: root.media ? Math.max(1,root.media.duration) : 1
        value: root.media ? root.media.position : 0
        onMoved: root.media.position = value
        Accessible.name: qsTr("Voice playback position")
    }
    Label {
        readonly property int seconds: root.media ? Math.floor((root.media.position || root.media.duration)/1000) : 0
        text: root.failed ? qsTr("Retry") : !root.media ? qsTr("Audio") : root.media.error ? qsTr("Error") :
            !root.media.source.toString() ? qsTr("Loading…") :
            Math.floor(seconds/60) + ":" + String(seconds%60).padStart(2,"0")
        font.pixelSize: 12
    }
}
