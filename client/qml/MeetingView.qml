import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "components"
import "theme"

Page {
    id: page
    objectName: "MeetingView"
    readonly property Theme theme: Theme {}
    background: Rectangle { color: page.theme.bg }
    Component.onCompleted: {
        if (Call.meetingConversationId && Chat.activeConversationId !== Call.meetingConversationId)
            Chat.openConversation(Call.meetingConversationId, Call.meetingTitle)
    }

    header: ToolBar {
        implicitHeight: 74
        background: Rectangle { color: page.theme.bg }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 22
            anchors.rightMargin: 20
            spacing: 16
            Glyph { name: "video"; color: page.theme.accent; size: 25 }
            Label {
                Layout.fillWidth: true
                font.pixelSize: 20
                font.weight: Font.DemiBold
                text: Call.meetingTitle || qsTr("Meeting")
                textFormat: Text.PlainText
                elide: Text.ElideRight
            }
            Label { text: qsTr("Participants  %1").arg(grid.count); color: page.theme.textMuted }
            TextEdit {
                font.family: Qt.platform.os === "windows" ? "Segoe UI" : Qt.application.font.family
                id: code
                text: Call.meetingCode
                color: page.theme.text
                font.weight: Font.DemiBold
                font.pixelSize: 16
                selectByMouse: true
                readOnly: true
            }
            ActionButton {
                glyph: copied.running ? "check" : "copy"
                text: copied.running ? qsTr("Copied") : qsTr("Copy code")
                onClicked: {
                    code.selectAll()
                    code.copy()
                    code.deselect()
                    copied.restart()
                }
                Timer { id: copied; interval: 1500 }
            }
        }
    }
    GridView {
        id: grid
        anchors.fill: parent
        anchors.margins: 10
        anchors.topMargin: 0
        anchors.rightMargin: chatPanel.widthHint + 10
        anchors.bottomMargin: 96
        clip: true
        readonly property int columns: Math.max(1, Math.ceil(Math.sqrt(count)))
        cellWidth: Math.floor(width / columns)
        cellHeight: Math.floor(height / Math.max(1, Math.ceil(count / columns)))
        model: Call.participants
        delegate: Item {
            id: cell
            required property var model
            width: grid.cellWidth
            height: grid.cellHeight
            VideoTile {
                id: tile
                anchors.fill: parent
                anchors.margins: 5
                displayName: cell.model.displayName
                seed: cell.model.userId
                audioOn: isLocal ? Call.micEnabled : cell.model.audioOn
                videoOn: isLocal ? Call.cameraEnabled || Call.screenSharing : cell.model.videoOn
                speaking: cell.model.speaking
                isLocal: cell.model.isLocal
                screenShare: isLocal && Call.screenSharing
                Component.onCompleted: {
                    if (isLocal)
                        Call.attachLocalPreview(videoSink)
                    else
                        Call.attachVideoSink(seed, videoSink)
                }
                Component.onDestruction: if (!isLocal && seed) Call.detachVideoSink(seed)
            }
        }
    }
    CallMediaControls {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 16
        chatOpen: chatPanel.open
        leaveText: qsTr("Leave")
        onLeaveRequested: Call.leaveMeeting()
        onChatRequested: chatPanel.open = !chatPanel.open
    }
    InCallChatPanel { id: chatPanel; title: qsTr("Meeting chat") }
}
