import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "components"
import "theme"

Page {
    id: page
    required property var sessionCall
    required property var conversation
    readonly property bool small: !!Window.window?.mini
    onSmallChanged: if (small && chatPanel) chatPanel.open=false
    objectName: "CallView"
    readonly property Theme theme: Theme {}
    readonly property bool inCall: page.sessionCall.state === 3
    readonly property bool incoming: page.sessionCall.state === 2
    background: Rectangle { color: page.theme.bg }
    function connectCall() {
        if (!inCall || !page.sessionCall.peerId)
            return
        page.sessionCall.attachLocalPreview(localTile.videoSink)
        if (page.conversation.activePeerId !== page.sessionCall.peerId)
            page.conversation.openConversationWith(page.sessionCall.peerId, page.sessionCall.peerName)
    }
    Connections {
        target: page.sessionCall
        function onStateChanged() { page.connectCall() }
    }
    Component.onCompleted: connectCall()

    Item {
        id: remoteTile
        objectName: "callStage"
        visible: page.inCall
        TapHandler { onDoubleTapped: page.Window.window.toggleFull() }
        anchors.fill: parent
        anchors.margins: page.theme.gapLg
        anchors.rightMargin: chatPanel.widthHint + 16
        anchors.bottomMargin: page.small ? 57 : 103
        Repeater {
            model: page.inCall ? page.sessionCall.participants : null
            delegate: Loader {
                id: participant
                required property var model
                anchors.fill: parent
                active: model.userId === page.sessionCall.peerId
                sourceComponent: VideoTile {
                    objectName: "remoteVideo"
                    displayName: participant.model.displayName
                    seed: participant.model.userId
                    voiceLevel: participant.model.voiceLevel
                    audioOn: participant.model.audioOn
                    videoOn: participant.model.videoOn
                    Component.onCompleted: page.sessionCall.attachVideoSink(seed, videoSink)
                    Component.onDestruction: if (seed) page.sessionCall.detachVideoSink(seed)
                }
            }
        }
    }
    VideoTile {
        id: localTile
        visible: page.inCall && (!page.small || videoOn)
        anchors.right: remoteTile.right
        anchors.bottom: remoteTile.bottom
        anchors.margins: 18
        width: Math.min(240, remoteTile.width * 0.31)
        height: Math.min(remoteTile.height * 0.40, width / Math.max(0.2, contentAspect))
        isLocal: true
        voiceLevel: page.sessionCall.localLevel
        audioOn: page.sessionCall.micEnabled
        videoOn: page.sessionCall.cameraEnabled || page.sessionCall.screenSharing
        screenShare: page.sessionCall.screenSharing
        displayName: Session.displayName
        seed: Session.userId
    }
    Column {
        visible: !page.inCall
        anchors.centerIn: parent
        anchors.verticalCenterOffset: -35
        spacing: page.theme.gap
        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 164
            height: width
            Rectangle {
                anchors.centerIn: parent
                width: 142; height: width; radius: width / 2
                color: page.theme.accent
                opacity: 0.12
                SequentialAnimation on scale {
                    running: !page.inCall && page.visible
                    loops: Animation.Infinite
                    NumberAnimation { from: 1; to: 1.15; duration: 800; easing.type: Easing.InOutSine }
                    NumberAnimation { from: 1.15; to: 1; duration: 950; easing.type: Easing.InOutSine }
                }
            }
            Avatar { anchors.centerIn: parent; name: page.sessionCall.peerName; seed: page.sessionCall.peerId; size: 128 }
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            font.pixelSize: 28
            font.weight: Font.DemiBold
            textFormat: Text.PlainText
            text: page.sessionCall.peerName
            width: Math.min(implicitWidth, page.width - 140)
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            color: page.theme.textMuted
            font.pixelSize: 17
            text: page.incoming ? (page.sessionCall.videoCall ? qsTr("Incoming video call") : qsTr("Incoming voice call"))
                                : qsTr("Calling…")
        }
    }
    Row {
        visible: !page.inCall
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 30
        spacing: 32
        Column {
            spacing: 8
            ActionButton {
                anchors.horizontalCenter: parent.horizontalCenter
                implicitHeight: 56
                cornerRadius: 28
                iconSize: 25
                kind: "danger"
                glyph: "close"
                hint: cancelLabel.text
                onClicked: page.incoming ? page.sessionCall.rejectCall() : page.sessionCall.hangup()
            }
            Label { id: cancelLabel; anchors.horizontalCenter: parent.horizontalCenter; text: page.incoming ? qsTr("Decline") : qsTr("Cancel") }
        }
        Column {
            visible: page.incoming
            spacing: 8
            ActionButton {
                objectName: "answerCall"
                anchors.horizontalCenter: parent.horizontalCenter
                implicitHeight: 56
                cornerRadius: 28
                iconSize: 25
                kind: "primary"
                glyph: "phone"
                hint: answerLabel.text
                background: Rectangle {
                    radius: 28
                    color: parent.down ? "#157b55" : parent.hovered ? "#24ac76" : "#169767"
                    border.color: page.theme.accent
                    border.width: parent.visualFocus ? 2 : 0
                }
                onClicked: page.sessionCall.acceptCall()
            }
            Label { id: answerLabel; anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Answer") }
        }
    }
    CallMediaControls { sessionCall: page.sessionCall; conversation: page.conversation;
        visible: page.inCall && !page.small
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 16
        chatOpen: chatPanel.open
        onLeaveRequested: page.sessionCall.hangup()
        onChatRequested: chatPanel.open = !chatPanel.open
    }
    InCallChatPanel { sessionCall: page.sessionCall; conversation: page.conversation; id: chatPanel; title: page.sessionCall.peerName }
}
