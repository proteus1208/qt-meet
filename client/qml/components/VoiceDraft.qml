import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import "../theme"

RowLayout {
    id: draft
    required property var chat
    readonly property Theme theme: Theme {}
    readonly property bool live: chat.recording
    readonly property bool playing: audio.playbackState === MediaPlayer.PlayingState
    readonly property real progress: audio.position / Math.max(1,audio.duration)
    readonly property var levels: chat.voiceLevels
    spacing: 9
    function finish(send) {
        audio.stop()
        audio.source=""
        chat.finishVoice(send)
    }
    onVisibleChanged: if (!visible) audio.stop()
    Connections {
        target: draft.chat
        function onVoiceChanged() {
            if (audio.source.toString() !== draft.chat.voicePreview.toString()) audio.source = draft.chat.voicePreview
        }
    }
    MediaPlayer { id: audio; audioOutput: AudioOutput {} }
    Rectangle {
        visible: draft.live
        Layout.leftMargin: 10; width: 11; height: 11; radius: 6; color: draft.theme.danger
        scale: Math.min(1.65,1+(draft.levels[draft.levels.length-1] || 0)*2)
        Behavior on scale { NumberAnimation { duration: 60 } }
    }
    ActionButton {
        visible: !draft.live
        kind:"quiet"; glyph:draft.playing ? "pause":"play"; hint:qsTr("Preview recording")
        onClicked: if (draft.playing) audio.pause(); else audio.play()
    }
    Item {
        id: graph
        readonly property int barCount: Math.max(1,Math.min(96,Math.floor(width/4)))
        Layout.fillWidth: true; implicitHeight: 38
        Repeater {
            model: draft.visible ? graph.barCount : 0
            Rectangle {
                required property int index
                readonly property real step: graph.width/graph.barCount
                readonly property real ratio: index / Math.max(1, graph.barCount-1)
                readonly property real amplitude: draft.levels[Math.floor(ratio*(draft.levels.length-1))] || 0
                x: index*step
                width: Math.max(2,step-1.8); radius:width/2
                anchors.verticalCenter:parent.verticalCenter
                height: Math.max(3, Math.min(36, Math.sqrt(amplitude)*40))
                color: draft.live ? draft.theme.accent : ratio <= draft.progress ? draft.theme.accent : draft.theme.textDim
            }
        }
        MouseArea {
            anchors.fill:parent
            enabled: !draft.live && audio.seekable
            cursorShape: Qt.PointingHandCursor
            onClicked: e => { audio.position=Math.round(e.x/width*audio.duration); audio.play() }
        }
        Rectangle {
            visible: !draft.live
            width: 2; height: parent.height
            x: draft.progress*parent.width; color: draft.theme.accent
        }
    }
    Label {
        readonly property int sec: Math.floor((draft.playing ? audio.position : draft.chat.voiceDuration)/1000)
        text: Math.floor(sec/60)+":"+String(sec%60).padStart(2,"0"); font.pixelSize:13
    }
    ActionButton { visible: !draft.live; glyph:"trash"; ink:draft.theme.danger; kind:"quiet"; hint:qsTr("Discard recording"); onClicked:draft.finish(false) }
    ActionButton { visible: !draft.live; glyph:"send"; kind:"primary"; hint:qsTr("Send recording"); onClicked:draft.finish(true) }
}
