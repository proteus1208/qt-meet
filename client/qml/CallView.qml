import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "components"
import "theme"

Page {
    id: page
    objectName: "CallView"
    readonly property Theme theme: Theme {}
    readonly property bool inCall: Call.state === 3
    readonly property bool incoming: Call.state === 2
    background: Rectangle { color: page.theme.bg }
    function connectCall() {
        if (!inCall || !Call.peerId)
            return
        Call.attachLocalPreview(localTile.videoSink)
        if (Chat.activePeerId !== Call.peerId)
            Chat.openConversationWith(Call.peerId, Call.peerName)
    }
    Connections {
        target: Call
        function onStateChanged() { page.connectCall() }
    }
    Component.onCompleted: connectCall()

    Item {
        id: remoteTile
        visible: page.inCall
        anchors.fill: parent
        anchors.margins: 16
        anchors.rightMargin: chatPanel.widthHint + 16
        anchors.bottomMargin: 103
        Repeater {
            model: page.inCall ? Call.participants : null
            delegate: Loader {
                id: participant
                required property var model
                anchors.fill: parent
                active: model.userId === Call.peerId
                sourceComponent: VideoTile {
                    objectName: "remoteVideo"
                    displayName: participant.model.displayName
                    seed: participant.model.userId
                    audioOn: participant.model.audioOn
                    videoOn: participant.model.videoOn
                    Component.onCompleted: Call.attachVideoSink(seed, videoSink)
                    Component.onDestruction: if (seed) Call.detachVideoSink(seed)
                }
            }
        }
    }
    VideoTile {
        id: localTile
        visible: page.inCall
        anchors.right: remoteTile.right
        anchors.bottom: remoteTile.bottom
        anchors.margins: 18
        width: Math.min(240, remoteTile.width * 0.31)
        height: Math.min(remoteTile.height * 0.40, width / Math.max(0.2, contentAspect))
        isLocal: true
        audioOn: Call.micEnabled
        videoOn: Call.cameraEnabled || Call.screenSharing
        screenShare: Call.screenSharing
        displayName: Session.displayName
        seed: Session.userId
    }
    Column {
        visible: !page.inCall
        anchors.centerIn: parent
        spacing: 22
        Avatar { anchors.horizontalCenter: parent.horizontalCenter; name: Call.peerName; seed: Call.peerId; size: 108 }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            font.pixelSize: 28
            font.weight: Font.DemiBold
            textFormat: Text.PlainText
            text: Call.peerName
            width: Math.min(implicitWidth, page.width - 140)
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            color: page.theme.textMuted
            font.pixelSize: 17
            text: page.incoming ? (Call.cameraEnabled ? qsTr("Incoming video call") : qsTr("Incoming voice call"))
                                : qsTr("Calling…")
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 15
            ActionButton {
                kind: "danger"
                text: page.incoming ? qsTr("Decline") : qsTr("Cancel call")
                onClicked: page.incoming ? Call.rejectCall() : Call.hangup()
            }
            ActionButton {
                visible: page.incoming
                kind: "primary"
                text: qsTr("Accept")
                glyph: "phone"
                onClicked: Call.acceptCall()
            }
        }
    }
    CallMediaControls {
        visible: page.inCall
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 16
        chatOpen: chatPanel.open
        onLeaveRequested: Call.hangup()
        onChatRequested: chatPanel.open = !chatPanel.open
    }
    InCallChatPanel { id: chatPanel; title: Call.peerName }
}
