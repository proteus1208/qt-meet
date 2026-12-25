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
    background: Rectangle { color: "#14171c" }
    readonly property var host: Window.window
    readonly property bool focused: stage.focused
    function openChat() {
        stage.focusKey=""
        chatPanel.open=true
    }
    Component.onCompleted: {
        if (page.sessionCall.meetingConversationId && page.conversation.activeConversationId !== page.sessionCall.meetingConversationId)
            page.conversation.openConversation(page.sessionCall.meetingConversationId, page.sessionCall.meetingTitle)
    }

    SessionStatus {
        visible: !page.focused
        sessionCall: page.sessionCall
        compact: page.small
        participants: stage.participants
        anchors.top: parent.top; anchors.topMargin: 10
        anchors.left: parent.left; anchors.leftMargin: 16
        anchors.right: parent.right; anchors.rightMargin: chatPanel.widthHint+(codeButton.visible ? codeButton.width+30 : 12)
        z: 3
    }
    ActionButton {
        id: codeButton
        visible: !page.small && !page.focused
        anchors.top: parent.top; anchors.topMargin: 10
        anchors.right: parent.right; anchors.rightMargin: chatPanel.widthHint+16
        glyph: copied.running ? "check" : "copy"
        text: copied.running ? qsTr("Copied") : page.sessionCall.meetingCode
        hint: qsTr("Copy meeting code")
        kind: "quiet"; ink: "#e5e9ff"; implicitHeight: 34; cornerRadius: 17; iconSize: 16
        background: Rectangle { radius: 17; color: codeButton.hovered ? "#343e59" : "#20283c"; border.color: "#36415b" }
        onClicked: { Chat.copyText(page.sessionCall.meetingCode); copied.restart() }
        Timer { id: copied; interval: 1500 }
    }
    SessionStage {
        id: stage
        sessionCall: page.sessionCall
        compact: page.small
        objectName: "meetingStage"
        color: "#14171c"
        anchors.fill: parent
        anchors.margins: page.small ? 2 : page.focused ? 0 : 8
        anchors.topMargin: page.small ? 2 : page.focused ? 0 : 48
        anchors.rightMargin: chatPanel.widthHint + (page.small ? 2 : page.focused ? 0 : 8)
        anchors.bottomMargin: page.small ? 56 : page.focused ? 0 : 80
    }
    CallMediaControls {
        stage: stage
        visible: !page.small && !page.focused
        sessionCall: page.sessionCall
        conversation: page.conversation
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 0
        chatOpen: chatPanel.open
        leaveText: qsTr("Leave")
        onLeaveRequested: page.sessionCall.leaveMeeting()
        onChatRequested: chatPanel.open = !chatPanel.open
    }
    InCallChatPanel { visible: open && !page.focused; sessionCall: page.sessionCall; conversation: page.conversation; id: chatPanel; title: qsTr("Meeting chat") }
}
