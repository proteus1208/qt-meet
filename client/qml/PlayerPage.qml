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
    readonly property bool inFolder: !!host?.playlist?.length
    readonly property bool controlsVisible: videos.visible || showing || !playing || audioOnly || seek.pressed || volume.pressed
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
    function togglePlayback() { clickDelay.stop(); playing ? player.pause() : player.play(); reveal() }
    function skip(ms) {
        if (player.seekable) player.position=Math.max(0,Math.min(player.duration,player.position+ms))
        reveal()
    }
    function adjustVolume(delta) {
        volume.value=Math.max(0,Math.min(1,volume.value+delta))
        sound.muted=false
        Shell.setPlayerVolume(volume.value)
        reveal()
    }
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
    readonly property bool nativeFile:typeof Explorer==="undefined"
    Component.onDestruction: {
        if (nativeFile) { player.stop(); player.source="" }
        else Explorer.stopPlayback(player)
    }
    Shortcut { sequence: "Escape"; enabled: page.visible && !!page.host; onActivated: page.full ? page.restore() : page.leave() }
    Shortcut { sequence:"Space"; autoRepeat:false; enabled:page.visible && !!page.host; onActivated:page.togglePlayback() }
    Shortcut { sequence:"Left"; enabled:page.visible && !!page.host; onActivated:page.skip(-5000) }
    Shortcut { sequence:"Right"; enabled:page.visible && !!page.host; onActivated:page.skip(5000) }
    Shortcut { sequence:"Up"; enabled:page.visible && !!page.host; onActivated:page.adjustVolume(0.05) }
    Shortcut { sequence:"Down"; enabled:page.visible && !!page.host; onActivated:page.adjustVolume(-0.05) }
    Shortcut { sequence: "F"; enabled: page.visible && !!page.host; onActivated: page.toggleFull() }
    Timer { id: hide; interval: 2600; running: true; onTriggered: page.showing = false }
    Timer { id: clickDelay; interval: Qt.styleHints.mouseDoubleClickInterval; onTriggered: page.togglePlayback() }
    Timer {
        running: !page.nativeFile && page.visible && page.controlsVisible
        repeat: true
        interval: 250
        onTriggered: page.ranges = Explorer.bufferedRanges(player)
    }
    MediaPlayer {
        id: player
        objectName: "mediaPlayer"
        videoOutput: output
        audioOutput: AudioOutput { id: sound; volume: volume.value }
        Component.onCompleted: {
            if (page.sourceUrl.toString()) {
                if (page.nativeFile) { player.source=page.sourceUrl; player.play() }
                else Explorer.startPlayback(player,page.sourceUrl)
            }
        }
    }
    VideoSurface { id: output; anchors.fill: parent }
    Column {
        id:audioArtwork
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
            Glyph { anchors.centerIn: parent; name: "music"; size: 62; visible:!pauseIndicator.visible }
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
    Rectangle {
        id:pauseIndicator
        objectName:"pauseIndicator"
        anchors.centerIn:parent
        anchors.verticalCenterOffset:page.audioOnly ? (138-audioArtwork.height)/2 : 0
        width:78; height:78; radius:39; color:"#b00a0e18"
        opacity:!player.error && (player.playbackState===MediaPlayer.PausedState || player.mediaStatus===MediaPlayer.EndOfMedia) ? 0.86 : 0
        visible:opacity>0
        Behavior on opacity { NumberAnimation { duration:140 } }
        Glyph { name:player.mediaStatus===MediaPlayer.EndOfMedia ? "play" : "pause"; anchors.centerIn:parent; size:38; color:"white" }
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
        focusPolicy:Qt.NoFocus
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
                buffered: pressed ? [] : page.ranges
                onMoved: if (!pressed) player.position = value
                onPressedChanged: if (!pressed) player.position = value
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: page.width<620 ? 2 : 8
                MovieButton { visible:page.host?.playlist?.length>1; glyph:"back"; hint:qsTr("Previous video"); onClicked:page.host.playAt(page.host.playlistIndex-1) }
                MovieButton {
                    objectName: "playPause"
                    glyph: page.playing ? "pause" : "play"
                    hint: page.playing ? qsTr("Pause") : qsTr("Play")
                    onClicked: page.togglePlayback()
                }
                MovieButton { objectName:"nextVideo"; visible:page.host?.playlist?.length>1; glyph:"next"; hint:qsTr("Next video"); onClicked:page.host.playAt(page.host.playlistIndex+1) }
                MovieButton {
                    objectName:"folderVideos"; visible:page.inFolder; glyph:"folder"
                    text:page.inFolder ? String(page.host.playlist.length) : ""
                    hint:qsTr("Videos in this folder"); onClicked:videos.open()
                }
                Label { visible:page.width>=540 || !page.inFolder; color: "white"; text: page.time(seek.pressed ? seek.value : player.position) + "  /  " + page.time(player.duration) }
                Item { Layout.fillWidth: true }
                MovieButton { glyph: sound.muted ? "muted" : "speaker"; hint: qsTr("Mute / unmute"); onClicked: sound.muted = !sound.muted }
                Track {
                    id: volume; objectName: "playerVolume"
                    Accessible.name: qsTr("Volume")
                    Layout.preferredWidth: 108
                    Component.onCompleted: value = Shell.playerVolume()
                    onMoved: { sound.muted = false; Shell.setPlayerVolume(volume.value) }
                }
                MovieButton {
                    glyph: page.full ? "collapse" : "expand"
                    hint: page.full ? qsTr("Exit full screen") : qsTr("Full screen")
                    onClicked: page.toggleFull()
                }
            }
        }
    }
    Popup {
        id:videos
        width:Math.min(370,page.width-24); height:Math.min(page.height-98,videoList.count*42+18)
        x:12; y:page.height-height-87; padding:8; focus:true
        onOpened:{ videoList.positionViewAtIndex(page.host.playlistIndex,ListView.Contain); page.reveal() }
        background:Rectangle { color:"#f21a1f29"; border.color:"#47ffffff"; radius:12 }
        contentItem:ListView {
            id:videoList; clip:true; model:page.host?.playlist || []
            ScrollBar.vertical:ChatScrollBar {}
            delegate:ItemDelegate {
                id:clipRow
                required property var modelData
                required property int index
                width:videoList.width; height:42
                highlighted:index===page.host.playlistIndex
                background:Rectangle { radius:7; color:clipRow.highlighted?"#454278":clipRow.hovered?"#26ffffff":"transparent" }
                contentItem:Label { text:clipRow.modelData.name; textFormat:Text.PlainText; elide:Text.ElideMiddle; color:"white" }
                onClicked:{ videos.close(); page.host.playAt(index) }
            }
        }
    }
    component Track: Slider {
        id: slider
        focusPolicy:Qt.NoFocus
        property var buffered: []
        onHoveredChanged: page.reveal()
        background: Rectangle {
            x: slider.leftPadding + slider.handle.width/2
            y: slider.topPadding + slider.availableHeight / 2 - height / 2
            width: slider.availableWidth-slider.handle.width
            height: slider.hovered ? 7 : 5
            radius: 3
            color: "#3fffffff"
            Repeater {
                model: slider.buffered
                Rectangle {
                    required property var modelData
                    x: slider.visualPosition * parent.width
                    width: Math.max(0,(modelData.start+modelData.length-slider.visualPosition)*parent.width)
                    height: parent.height
                    radius: 3; color: "#cbd6ee"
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
