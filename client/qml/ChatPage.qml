import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "components"
import "theme"

RowLayout {
    id: root
    readonly property Theme theme: Theme {}
    property bool showShared: width >= 990
    property bool people: false
    signal peopleRequested()
    signal meetingRequested()
    spacing: 0
    function findPeople() {
        search.forceActiveFocus()
        search.selectAll()
        Chat.searchUsers(search.text)
    }
    onPeopleChanged: {
        if (!people) {
            search.clear()
            Chat.searchUsers("")
        }
    }

    Rectangle {
        Layout.fillHeight: true
        Layout.preferredWidth: Math.min(318, Math.max(262, root.width * 0.30))
        color: root.theme.surface
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 14
            anchors.topMargin: 25
            spacing: 16
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 6
                Label {
                    Layout.fillWidth: true
                    text: root.people ? qsTr("People") : qsTr("Chats")
                    font.pixelSize: 25
                    font.weight: Font.DemiBold
                }
                ActionButton {
                    visible: !root.people
                    implicitHeight: 36
                    kind: "selected"
                    glyph: "plus"
                    hint: qsTr("Start a chat")
                    onClicked: root.peopleRequested()
                }
            }
            Field {
                id: search
                objectName: "search"
                glyph: "search"
                font.pixelSize: 14
                Layout.preferredHeight: 43
                Layout.fillWidth: true
                placeholderText: qsTr("Search people")
                rightPadding: 40
                onTextEdited: {
                    if (!root.people) {
                        root.peopleRequested()
                        deselect()
                    }
                    Chat.searchUsers(text)
                }
                ActionButton {
                    anchors.right: parent.right
                    anchors.rightMargin: 5
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !!search.text
                    implicitHeight: 31
                    kind: "quiet"
                    glyph: "close"
                    hint: qsTr("Clear search")
                    onClicked: {
                        search.clear()
                        root.findPeople()
                    }
                }
            }
            Label {
                visible: !root.people && recents.count === 0
                Layout.leftMargin: 6
                text: qsTr("Start a conversation")
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: root.theme.textDim
            }

            component Contact: ItemDelegate {
                id: contact
                required property var model
                property bool directory: false
                readonly property var peer: directory ? model.userId : model.peerUserId
                readonly property string title: directory ? model.displayName : model.title
                readonly property bool selected: peer ? Chat.activePeerId === peer
                                                       : Chat.activeConversationId === model.conversationId
                width: ListView.view.width
                height: 70
                padding: 10
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                PressFeedback { ink: root.theme.accent; radius: 12 }
                background: Rectangle {
                    color: contact.selected ? root.theme.accentSoft :
                           contact.hovered || contact.visualFocus ? root.theme.surfaceHover : "transparent"
                    radius: 12
                }
                contentItem: RowLayout {
                    spacing: 12
                    Avatar {
                        name: contact.title
                        seed: contact.peer
                        presence: contact.directory ? contact.model.presence : -1
                    }
                    ColumnLayout {
                        spacing: 4
                        Layout.fillWidth: true
                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: contact.title
                                textFormat: Text.PlainText
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Label {
                                visible: !contact.directory
                                text: contact.directory ? "" : Qt.formatTime(new Date(Number(contact.model.lastTimestamp)), "hh:mm")
                                color: root.theme.textDim
                                font.pixelSize: 11
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: contact.directory ? "@" + contact.model.username + "  ·  " + root.theme.presenceText(contact.model.presence)
                                                        : contact.model.lastText.replace(/\s+/g, " ")
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                font.pixelSize: 13
                                color: root.theme.textMuted
                            }
                            Rectangle {
                                visible: !contact.directory && contact.model.unread > 0
                                implicitWidth: Math.max(20, badge.implicitWidth + 10)
                                implicitHeight: 20
                                radius: 10
                                color: root.theme.primary
                                Label {
                                    id: badge
                                    color: "white"
                                    anchors.centerIn: parent
                                    font.pixelSize: 11
                                    text: contact.directory ? "" : contact.model.unread
                                }
                            }
                        }
                    }
                }
                onClicked: {
                    if (peer)
                        Chat.openConversationWith(peer, title)
                    else
                        Chat.openConversation(model.conversationId, title)
                    thread.focusInput()
                }
            }
            ListView {
                id: recents
                visible: !root.people && count > 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: Chat.conversations
                clip: true
                spacing: 4
                delegate: Contact {}
                ScrollBar.vertical: ScrollBar {}
            }
            ListView {
                id: directoryList
                visible: root.people || recents.count === 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: Chat.searchResults
                clip: true
                spacing: 4
                delegate: Contact { directory: true }
                ScrollBar.vertical: ScrollBar {}
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 24
                    visible: !directoryList.count
                    text: search.text ? qsTr("No people found") : qsTr("No other accounts yet")
                    color: root.theme.textDim
                    font.pixelSize: 13
                }
            }
        }
    }
    Rectangle { Layout.fillHeight: true; Layout.preferredWidth: 1; color: root.theme.border }
    Item {
        Layout.fillWidth: true
        Layout.minimumWidth: 310
        Layout.fillHeight: true
        Column {
            visible: !Chat.canSend
            anchors.centerIn: parent
            spacing: 15
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 92; height: 92; radius: 32
                color: root.theme.accentSoft
                rotation: -8
                Glyph { anchors.centerIn: parent; name: "chat"; size: 46; color: root.theme.accent }
            }
            Item { width: 1; height: 2 }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Start a conversation")
                font.pixelSize: 26
                font.weight: Font.DemiBold
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Select someone to message or call.")
                color: root.theme.textMuted
                font.pixelSize: 15
            }
            Item { width: 1; height: 3 }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 10
                ActionButton { text: qsTr("Find people"); kind: "primary"; glyph: "people"; onClicked: root.peopleRequested() }
                ActionButton { text: qsTr("Meetings"); glyph: "video"; onClicked: root.meetingRequested() }
            }
        }
        ColumnLayout {
            anchors.fill: parent
            visible: Chat.canSend
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 16
                spacing: 12
                Avatar { name: Chat.activePeerName; seed: Chat.activePeerId; size: 46 }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    Label {
                        Layout.fillWidth: true
                        text: Chat.activePeerName
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                    }
                    Label {
                        text: Chat.activePeerId ? root.theme.presenceText(Chat.activePeerPresence) : qsTr("Meeting chat")
                        color: Chat.activePeerId && Chat.activePeerPresence === 1 ? root.theme.success : root.theme.textMuted
                        font.pixelSize: 13
                    }
                }
                ActionButton {
                    objectName: "voice"
                    visible: !!Chat.activePeerId
                    enabled: !Call.joining
                    glyph: "phone"
                    hint: qsTr("Voice call")
                    onClicked: Call.callUser(Chat.activePeerId, Chat.activePeerName, false)
                }
                ActionButton {
                    objectName: "video"
                    visible: !!Chat.activePeerId
                    enabled: !Call.joining
                    glyph: "video"
                    kind: "primary"
                    text: !root.showShared && root.width > 900 ? qsTr("Video call") : ""
                    hint: qsTr("Video call")
                    onClicked: Call.callUser(Chat.activePeerId, Chat.activePeerName, true)
                }
                ActionButton {
                    objectName: "sharedToggle"
                    glyph: "panel"
                    kind: root.showShared ? "selected" : "quiet"
                    hint: qsTr("Shared images, videos and links")
                    onClicked: root.showShared = !root.showShared
                }
            }
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: root.theme.border }
            ChatThread { id: thread; Layout.fillWidth: true; Layout.fillHeight: true }
        }
    }
    SharedPanel {
        visible: root.showShared && Chat.canSend
        Layout.fillHeight: true
        Layout.preferredWidth: root.width < 920 ? 226 : 252
        onCloseRequested: root.showShared = false
    }
}
