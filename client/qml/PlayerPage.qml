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
    required property url sourceUrl
    property string mediaName
    property bool showing: true
    property int previousMode: Window.Windowed
    readonly property var host: Window.window
    readonly property bool full: !!host && host.visibility === Window.FullScreen
    readonly property bool playing: player.playbackState === MediaPlayer.PlayingState
    readonly property bool audioOnly: player.hasAudio && !player.hasVideo
    readonly property bool controlsVisible: showing || !playing || audioOnly || seek.pressed || volume.pressed
    property var ranges: []
    background: Rectangle {
        gradient: Gradient {
            GradientStop { position: 0; color: page.audioOnly ? "#29274a" : "#080910" }
            GradientStop { position: 1; color: "#080910" }
        }
    }
    function time(ms) {
        const seconds = Math.floor(Math.max(0, ms) / 1000)
        return Math.floor(seconds / 60) + ":" + String(seconds % 60).padStart(2, "0")
    }
    function reveal() { showing = true; hide.restart() }
    function togglePlayback() { playing ? player.pause() : player.play(); reveal() }
    function restore() {
        if (!host || !full) return
        Shell.setMaximized(host,previousMode === Window.Maximized)
    }
    function toggleFull() {
        if (!host) return
        if (full) restore()
        else {
            previousMode = host.visibility
            if (previousMode === Window.Maximized) Shell.setMaximized(host,false)
            host.showFullScreen()
        }
        reveal()
    }
    function leave() {
        restore()
        player.stop()
        if (page.host) page.host.close()
    }
    Component.onDestruction: player.stop()
    Shortcut { sequence: "Escape"; enabled: page.visible && !!page.host; onActivated: page.full ? page.restore() : page.leave() }
    Shortcut { sequence: "Space"; enabled: page.visible && !!page.host; onActivated: page.togglePlayback() }
    Shortcut { sequence: "F"; enabled: page.visible && !!page.host; onActivated: page.toggleFull() }
    Timer { id: hide; interval: 2600; running: true; onTriggered: page.showing = false }
    Timer { id: clickDelay; interval: Qt.styleHints.mouseDoubleClickInterval; onTriggered: page.togglePlayback() }
    Timer {
        running: page.visible && page.controlsVisible
        repeat: true
        interval: 500
        onTriggered: page.ranges = Explorer.bufferedRanges(player)
    }
    MediaPlayer {
        id: player
        objectName: "mediaPlayer"
        videoOutput: output
        audioOutput: AudioOutput { id: sound; volume: volume.value }
        Component.onCompleted: {
            if (page.sourceUrl.toString()) {
                source = page.sourceUrl
                play()
            }
        }
    }
    VideoSurface { id: output; anchors.fill: parent }
    Column {
        visible: page.audioOnly && !player.error
        anchors.centerIn: parent
        width: Math.min(page.width - 60, 600)
        spacing: 18
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 138; height: 138; radius: 42
            gradient: Gradient {
                GradientStop { position: 0; color: "#9885ff" }
                GradientStop { position: 1; color: "#5544b2" }
            }
            Glyph { anchors.centerIn: parent; name: "music"; size: 62 }
        }
        Label {
            width: parent.width
            text: page.mediaName
            horizontalAlignment: Text.AlignHCenter
            textFormat: Text.PlainText
            font.pixelSize: 24
            font.weight: Font.DemiBold
            color: "white"
            elide: Text.ElideMiddle
        }
    }
    Label {
        anchors.centerIn: parent
        width: parent.width * 0.8
        textFormat: Text.PlainText
        text: player.error ? player.errorString : player.mediaStatus === MediaPlayer.LoadingMedia ? qsTr("Loading…") : ""
        color: "white"
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
    }
    MouseArea {
        objectName: "playSurface"
        anchors.fill: parent
        hoverEnabled: true
        onPositionChanged: page.reveal()
        onClicked: clickDelay.restart()
        onDoubleClicked: { clickDelay.stop(); page.toggleFull() }
    }
    component MovieButton: ActionButton {
        kind: "quiet"
        ink: "white"
        background: Rectangle {
            radius: 12
            color: parent.hovered || parent.visualFocus ? "#55ffffff" : "#44000000"
        }
        onHoveredChanged: page.reveal()
    }
    Item {
        anchors.fill: parent
        opacity: page.controlsVisible ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 150 } }
        Rectangle {
            width: parent.width; height: 114
            gradient: Gradient {
                GradientStop { position: 0; color: "#bd000000" }
                GradientStop { position: 1; color: "transparent" }
            }
        }
        RowLayout {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 20
            spacing: 12
            MovieButton { objectName: "closePlayer"; glyph: "back"; hint: qsTr("Back"); onClicked: page.leave() }
            Label {
                Layout.fillWidth: true
                visible: !page.audioOnly && (page.host?.objectName !== "sessionWindow" || page.host.visibility === Window.FullScreen)
                text: page.mediaName || qsTr("Media player")
                textFormat: Text.PlainText
                color: "white"; font.pixelSize: 17; font.weight: Font.DemiBold
                elide: Text.ElideMiddle
            }
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width; height: 164
            gradient: Gradient {
                GradientStop { position: 0; color: "transparent" }
                GradientStop { position: 1; color: "#e0000000" }
            }
        }
        ColumnLayout {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 22
            spacing: 4
            Track {
                id: seek
                objectName: "seekSlider"
                Accessible.name: qsTr("Playback position")
                Layout.fillWidth: true
                enabled: player.seekable
                from: 0; to: Math.max(1, player.duration)
                value: player.position
                buffered: page.ranges
                onMoved: if (!pressed) player.position = value
                onPressedChanged: if (!pressed) player.position = value
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                MovieButton {
                    objectName: "playPause"
                    glyph: page.playing ? "pause" : "play"
                    hint: page.playing ? qsTr("Pause") : qsTr("Play")
                    onClicked: page.togglePlayback()
                }
                Label { color: "white"; text: page.time(seek.pressed ? seek.value : player.position) + "  /  " + page.time(player.duration) }
                Item { Layout.fillWidth: true }
                Rectangle {
                    visible:!page.ranges.length && !player.source.toString().startsWith("file:") && !player.error && page.width>690
                    implicitWidth:68; implicitHeight:5; color:"#50ffffff"; radius:3
                    Rectangle { height:parent.height; width:player.bufferProgress*parent.width; radius:3; color:"#8ee5ff" }
                }
                Label {
                    visible: !player.source.toString().startsWith("file:") && !player.error
                    text: page.ranges.length ? qsTr("Buffered  %1%").arg(Math.round(100 * page.ranges.reduce((n,r) => n + r.length, 0)))
                        : player.bufferProgress || player.mediaStatus === MediaPlayer.BufferingMedia
                          ? qsTr("Buffer  %1%").arg(Math.round(player.bufferProgress * 100)) : qsTr("Streaming")
                    color: "#cbcce2"; font.pixelSize: 12
                }
                MovieButton { glyph: sound.muted ? "muted" : "speaker"; hint: qsTr("Mute / unmute"); onClicked: sound.muted = !sound.muted }
                Track { id: volume; Accessible.name: qsTr("Volume"); Layout.preferredWidth: 108; value: 1; onMoved: sound.muted = false }
                MovieButton {
                    glyph: page.full ? "collapse" : "expand"
                    hint: page.full ? qsTr("Exit full screen") : qsTr("Full screen")
                    onClicked: page.toggleFull()
                }
            }
        }
    }
    component Track: Slider {
        id: slider
        property var buffered: []
        onHoveredChanged: page.reveal()
        background: Rectangle {
            x: slider.leftPadding
            y: slider.topPadding + slider.availableHeight / 2 - height / 2
            width: slider.availableWidth
            height: slider.hovered ? 7 : 5
            radius: 3
            color: "#3fffffff"
            Repeater {
                model: slider.buffered
                Rectangle {
                    required property var modelData
                    x: modelData.start * parent.width
                    width: modelData.length * parent.width
                    height: parent.height
                    radius: 3; color: "#a2dfed"
                }
            }
            Rectangle { width: slider.visualPosition * parent.width; height: parent.height; radius: 3; color: "#ad99ff" }
        }
        handle: Rectangle {
            x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
            y: slider.topPadding + slider.availableHeight / 2 - height / 2
            implicitWidth: 14; implicitHeight: 14; radius: 7
            color: "white"
        }
    }
}
