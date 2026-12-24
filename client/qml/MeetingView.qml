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
    objectName: "MeetingView"
    readonly property Theme theme: Theme {}
    background: Rectangle { color: page.theme.bg }
    readonly property var host: Window.window
    property double focusedUser: 0
    readonly property bool focused: !!host && host.full && focusedUser !== 0
    Connections {
        target: page.host
        function onFullChanged() { if (!page.host.full) page.focusedUser = 0 }
    }
    Component.onCompleted: {
        if (page.sessionCall.meetingConversationId && page.conversation.activeConversationId !== page.sessionCall.meetingConversationId)
            page.conversation.openConversation(page.sessionCall.meetingConversationId, page.sessionCall.meetingTitle)
    }

    header: ToolBar {
        visible: !page.focused && !page.small
        implicitHeight: 74
        background: Rectangle { color: page.theme.bg }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 22
            anchors.rightMargin: 20
            spacing: page.theme.gapLg
            Glyph { name: "video"; color: page.theme.accent; size: 25 }
            Label {
                Layout.fillWidth: true
                font.pixelSize: 20
                font.weight: Font.DemiBold
                text: page.sessionCall.meetingTitle || qsTr("Meeting")
                textFormat: Text.PlainText
                elide: Text.ElideRight
            }
            Label { visible: page.width >= 680; text: qsTr("Participants  %1").arg(grid.count); color: page.theme.textMuted }
            TextEdit {
                font.family: Qt.platform.os === "windows" ? "Segoe UI" : Qt.application.font.family
                id: code
                text: page.sessionCall.meetingCode
                color: page.theme.text
                font.weight: Font.DemiBold
                font.pixelSize: 16
                selectByMouse: true
                readOnly: true
            }
            ActionButton {
                glyph: copied.running ? "check" : "copy"
                text: page.width < 680 ? "" : hint
                hint: copied.running ? qsTr("Copied") : qsTr("Copy code")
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
        anchors.bottomMargin: page.small ? 55 : 96
        clip: true
        readonly property int columns: Math.max(1, Math.ceil(Math.sqrt(count)))
        cellWidth: Math.floor(width / columns)
        cellHeight: Math.floor(height / Math.max(1, Math.ceil(count / columns)))
        model: page.sessionCall.participants
        delegate: Item {
            id: cell
            required property var model
            width: grid.cellWidth
            height: grid.cellHeight
            VideoTile {
                id: tile
                objectName: "meetingTile-" + seed
                parent: page.focused && page.focusedUser === seed ? spotlight : cell
                TapHandler {
                    onDoubleTapped: {
                        page.focusedUser = page.host.full ? 0 : tile.seed
                        page.host.toggleFull()
                    }
                }
                anchors.fill: parent
                anchors.margins: 5
                displayName: cell.model.displayName
                seed: cell.model.userId
                audioOn: isLocal ? page.sessionCall.micEnabled : cell.model.audioOn
                videoOn: isLocal ? page.sessionCall.cameraEnabled || page.sessionCall.screenSharing : cell.model.videoOn
                voiceLevel: cell.model.voiceLevel
                isLocal: cell.model.isLocal
                screenShare: isLocal && page.sessionCall.screenSharing
                Component.onCompleted: {
                    if (isLocal)
                        page.sessionCall.attachLocalPreview(videoSink)
                    else
                        page.sessionCall.attachVideoSink(seed, videoSink)
                }
                Component.onDestruction: {
                    if (page.focusedUser === seed) page.focusedUser = 0
                    if (!isLocal && seed) page.sessionCall.detachVideoSink(seed)
                }
            }
        }
    }
    Rectangle {
        id: spotlight
        objectName: "meetingSpotlight"
        visible: page.focused
        anchors.fill: grid
        color: page.theme.bg
    }
    CallMediaControls { visible: !page.small; sessionCall: page.sessionCall; conversation: page.conversation;
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 16
        chatOpen: chatPanel.open
        leaveText: qsTr("Leave")
        onLeaveRequested: page.sessionCall.leaveMeeting()
        onChatRequested: chatPanel.open = !chatPanel.open
    }
    InCallChatPanel { sessionCall: page.sessionCall; conversation: page.conversation; id: chatPanel; title: qsTr("Meeting chat") }
}
