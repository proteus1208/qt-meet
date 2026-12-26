import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import QtMeet
import "components"

Page {
    id: page
    required property var sessionCall
    required property var conversation
    objectName: "ChannelWatchView"
    readonly property var channel:Call.channels.find(c=>c.id===sessionCall.channelId) || ({})
    title: sessionCall.channelName || qsTr("Live channel")
    readonly property var host: Window.window
    readonly property bool restricted: !sessionCall?.recordingAllowed || channel.recordingAllowed===false
    property bool shielded:false
    function guard() {
        if (host) shielded=Shell.protectVideo(host,restricted)
    }
    onRestrictedChanged: guard()
    onHostChanged: if (host) Qt.callLater(guard)
    Component.onCompleted: guard()
    Component.onDestruction: if (host) Shell.protectVideo(host,false)
    property bool showing: true
    readonly property bool chrome: showing || controls.interacting || !sessionCall.channelVideo || !picture.sourceRect.width
    background: Rectangle { color: "#080910" }
    function reveal() { showing=true; hide.restart() }
    Timer { id: hide; running: true; interval: 3000; onTriggered: page.showing=false }
    HoverHandler { onPointChanged: page.reveal() }
    Shortcut { sequence: "F"; enabled: !!page.host; onActivated: page.host.toggleFull() }
    Shortcut { sequence: "M"; enabled: !!page.host; onActivated: page.sessionCall.speakerEnabled=!page.sessionCall.speakerEnabled }
    VideoSurface {
        id: picture
        objectName: "channelPicture"
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectFit
        visible: page.sessionCall.channelVideo && (!page.restricted || page.shielded)
    }
    // There is one SFU publisher. Never open a local media player on the feed URL.
    Repeater {
        model: page.sessionCall.participants
        delegate: Item {
            required property var userId
            Component.onCompleted: page.sessionCall.attachVideoSink(userId,picture.videoSink)
            Component.onDestruction: if (page.sessionCall) page.sessionCall.detachVideoSink(userId)
        }
    }
    Column {
        anchors.centerIn: parent
        spacing: 16
        visible: !picture.visible || !picture.sourceRect.width
        Rectangle {
            color: "#20283e"; radius: 42; width: 84; height: width
            anchors.horizontalCenter: parent.horizontalCenter
            Glyph { anchors.centerIn: parent; name: picture.visible ? "live" : "speaker"; color:"#acbaff"; size:39 }
        }
        Label {
            color: "#d3d7e5"; font.pixelSize: 15; anchors.horizontalCenter: parent.horizontalCenter
            text: page.restricted && !page.shielded && page.sessionCall.channelVideo ? qsTr("Screen capture protection is unavailable on this device.") : picture.visible ? qsTr("Waiting for the live stream…") : qsTr("Live audio")
        }
    }
    MouseArea {
        anchors.fill: parent
        onDoubleClicked: page.host.toggleFull()
        onClicked: page.reveal()
        onWheel: wheel => {
            page.sessionCall.speakerEnabled=true
            page.sessionCall.speakerVolume=Math.min(1,Math.max(0,page.sessionCall.speakerVolume+wheel.angleDelta.y/2400))
            page.reveal()
        }
    }
    Item {
        anchors.fill: parent
        opacity: page.chrome ? 1 : 0
        visible: opacity>0
        Behavior on opacity { NumberAnimation { duration: 170 } }
        Rectangle {
            width: parent.width; height: 112
            gradient: Gradient {
                GradientStop { position: 0; color:"#ae000000" }
                GradientStop { position: 1; color:"transparent" }
            }
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width; height: 138
            gradient: Gradient {
                GradientStop { position: 0; color:"transparent" }
                GradientStop { position: 1; color:"#e9000000" }
            }
        }
        ActionButton {
            id: back
            x: 16; y: 14; implicitHeight: 36; cornerRadius: 18
            kind:"quiet"; ink:"white"; glyph:"back"; hint:qsTr("Leave channel")
            background: Rectangle { radius:18; color: back.hovered ? "#65ffffff" : "#76000000" }
            onClicked: page.sessionCall.leaveChannel()
        }
        Label {
            visible: !!page.host?.full
            x: status.x + 90; y: 20; width: Math.max(0,page.width-x-170)
            text: page.title; textFormat: Text.PlainText; elide: Text.ElideRight
            font.pixelSize: 17; font.weight: Font.DemiBold; color: "white"
            leftPadding: page.sessionCall.recording || page.sessionCall.savingRecording ? 128 : 0
        }
        Rectangle {
            id:audience
            anchors.right:parent.right; anchors.rightMargin:16; y:14
            width:audienceLabel.width+52; height:36; radius:18; color:"#76000000"
            Glyph { name:"people"; size:18; color:"white"; x:13; anchors.verticalCenter:parent.verticalCenter }
            Label {
                id:audienceLabel; x:38; anchors.verticalCenter:parent.verticalCenter
                color:"white"; text:qsTr("%1 watching").arg(page.channel.viewers || 0)
            }
        }
        CallMediaControls {
            id: controls
            sessionCall: page.sessionCall
            conversation: page.conversation
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 12
            watchMode: true
            onLeaveRequested: page.sessionCall.leaveChannel()
        }
    }
    SessionStatus {
        id: status
        anchors.left: parent.left
        anchors.leftMargin: page.chrome ? 62 : 16
        anchors.top: parent.top; anchors.topMargin: 15
        width: parent.width-80
        sessionCall: page.sessionCall
        live: true
        chrome: page.chrome
    }
}
