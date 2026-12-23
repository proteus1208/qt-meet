import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import QtMeet
import "theme"
import "components"

Page {
    id: page
    objectName: "PlayerPage"
    title: qsTr("Player")
    property string mediaName
    StackView.onDeactivating: player.pause()

    readonly property Theme theme: Theme {}
    readonly property bool audioOnly: player.hasAudio && !player.hasVideo
    readonly property bool isPlaying: player.playbackState === MediaPlayer.PlayingState

    MediaPlayer {
        id: player
        objectName: "mediaPlayer"
        videoOutput: videoOutput
        audioOutput: audioOut
        onErrorOccurred: function(error, errorString) {
            errorLabel.text = errorString || qsTr("Playback error")
        }
        Component.onCompleted: {
            if (Explorer.mediaUrl.toString().length > 0) {
                source = Explorer.mediaUrl
                play()
            }
        }
    }

    AudioOutput {
        id: audioOut
        volume: volumeSlider.value
    }

    header: ToolBar {
        implicitHeight: 68
        background: Rectangle { color: theme.surface }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 12
            ActionButton {
                objectName: "closePlayer"
                glyph: "back"
                text: qsTr("Back")
                onClicked: {
                    player.stop()
                    Explorer.clearMedia()
                    page.StackView.view.pop()
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    Layout.fillWidth: true
                    text: page.mediaName || page.title
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    color: theme.text
                    font.bold: true
                }
                Label {
                    text: {
                        switch (player.mediaStatus) {
                        case MediaPlayer.LoadingMedia: return qsTr("Loading…")
                        case MediaPlayer.BufferingMedia: return qsTr("Buffering…")
                        case MediaPlayer.InvalidMedia: return qsTr("Invalid media")
                        case MediaPlayer.EndOfMedia: return qsTr("Ended")
                        default: return page.isPlaying ? qsTr("Playing") : qsTr("Paused")
                        }
                    }
                    color: theme.textMuted
                    font.pixelSize: 12
                }
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: page.audioOnly ? theme.bg : "#000000"
    }

    VideoOutput {
        id: videoOutput
        anchors.fill: parent
        anchors.bottomMargin: controls.height
        fillMode: VideoOutput.PreserveAspectFit
    }

    Column {
        visible: page.audioOnly && !errorLabel.text
        anchors.centerIn: videoOutput
        width: Math.min(page.width - 64, 600)
        spacing: 18
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 120; height: 120; radius: 36
            gradient: Gradient {
                GradientStop { position: 0; color: theme.primary }
                GradientStop { position: 1; color: theme.accentSoft }
            }
            Glyph { anchors.centerIn: parent; name: "music"; size: 56 }
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: page.mediaName
            textFormat: Text.PlainText
            font.pixelSize: 24
            font.weight: Font.DemiBold
            elide: Text.ElideMiddle
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Audio  ·  %1").arg(page.formatMs(player.duration))
            color: theme.textMuted
        }
    }

    Label {
        id: errorLabel
        textFormat: Text.PlainText
        anchors.centerIn: parent
        visible: text.length > 0
        color: "white"
        width: parent.width * 0.8
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
    }

    Label {
        anchors.centerIn: parent
        visible: errorLabel.text.length === 0
                 && player.mediaStatus === MediaPlayer.LoadingMedia
        color: theme.textMuted
        text: qsTr("Loading…")
    }

    function formatMs(ms) {
        const s = Math.floor(Number(ms) / 1000)
        const m = Math.floor(s / 60)
        const r = s % 60
        return m + ":" + String(r).padStart(2, "0")
    }

    Rectangle {
        id: controls
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: controlsRow.implicitHeight + 20
        color: theme.surface

        RowLayout {
            id: controlsRow
            anchors.fill: parent
            anchors.margins: 10
            spacing: 10

            ActionButton {
                objectName: "playPause"
                glyph: page.isPlaying ? "pause" : "play"
                kind: "primary"
                text: page.isPlaying ? qsTr("Pause") : qsTr("Play")
                onClicked: page.isPlaying ? player.pause() : player.play()
            }
            ActionButton {
                glyph: "stop"
                hint: qsTr("Stop")
                onClicked: player.stop()
            }
            Label {
                text: page.formatMs(player.position)
                color: theme.text
            }
            TrackSlider {
                objectName: "seekSlider"
                Accessible.name: qsTr("Playback position")
                Layout.fillWidth: true
                from: 0
                to: Math.max(1, player.duration)
                value: player.position
                enabled: player.seekable
                onMoved: if (!pressed) player.position = value
                onPressedChanged: if (!pressed) player.position = value
            }
            Label {
                text: page.formatMs(player.duration)
                color: theme.textMuted
            }
            ActionButton {
                kind: "quiet"
                glyph: audioOut.muted ? "muted" : "speaker"
                hint: audioOut.muted ? qsTr("Unmute") : qsTr("Mute")
                onClicked: audioOut.muted = !audioOut.muted
            }
            TrackSlider {
                id: volumeSlider
                Accessible.name: qsTr("Volume")
                onMoved: audioOut.muted = false
                Layout.preferredWidth: 110
                from: 0
                to: 1
                value: 1
            }
        }
    }

    component TrackSlider: Slider {
        id: slider
        background: Rectangle {
            x: slider.leftPadding
            y: slider.topPadding + slider.availableHeight / 2 - height / 2
            width: slider.availableWidth
            height: 5
            radius: 3
            color: page.theme.border
            Rectangle {
                width: slider.visualPosition * parent.width
                height: parent.height
                radius: 3
                color: page.theme.accent
            }
        }
        handle: Rectangle {
            x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
            y: slider.topPadding + slider.availableHeight / 2 - height / 2
            implicitWidth: 16; implicitHeight: 16; radius: 8
            color: slider.pressed || slider.visualFocus ? "white" : page.theme.accent
        }
    }
    Component.onDestruction: player.stop()
}
