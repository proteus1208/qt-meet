import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "components"
import "theme"

RowLayout {
    id: root
    readonly property Theme theme: Theme {}
    property bool showShared: false
    property bool people: false
    property bool savedOnly: false
    property var target: ({peer: 0, chat: 0, title: "", kind: ""})
    readonly property var saved: Chat.contacts[String(target.peer)]
    readonly property bool blocked: Chat.blocked.indexOf(String(target.peer)) !== -1
    readonly property int rank: Chat.pins.indexOf(String(target.chat))
    function confirmHistory(removing) {
        historyDialog.removing = removing
        both.checked = false
        historyDialog.open()
    }
    Menu {
        id: chatMenu
        objectName: "chatContext"
        width: 235
        padding: 5
        background: Rectangle { color: root.theme.surface; radius: root.theme.radius; border.color: root.theme.border }
        MenuItem {
            text: qsTr("Open chat")
            onTriggered: {
                if (root.target.peer) Chat.openConversationWith(root.target.peer,root.target.title)
                else Chat.openConversation(root.target.chat,root.target.title)
                thread.focusInput()
            }
        }
        MenuItem {
            visible: !!root.target.chat
            height: visible ? implicitHeight : 0
            text: root.rank < 0 ? qsTr("Pin chat") : qsTr("Unpin chat")
            onTriggered: Chat.movePin(root.target.chat,root.rank < 0 ? 0 : -1)
        }
        MenuItem {
            visible: root.rank > 0
            height: visible ? implicitHeight : 0
            text: qsTr("Move pin up")
            onTriggered: Chat.movePin(root.target.chat,root.rank - 1)
        }
        MenuItem {
            visible: root.rank >= 0 && root.rank + 1 < Chat.pins.length
            height: visible ? implicitHeight : 0
            text: qsTr("Move pin down")
            onTriggered: Chat.movePin(root.target.chat,root.rank + 1)
        }
        MenuItem {
            visible: !!root.target.kind
            height: visible ? implicitHeight : 0
            text: root.target.kind === "group" ? qsTr("Group details") : qsTr("Channel details")
            onTriggered: directory.showDirectory(root.target.chat)
        }
        MenuItem {
            visible: !!root.target.peer
            height: visible ? implicitHeight : 0
            text: root.saved ? qsTr("Edit contact…") : qsTr("Add contact…")
            onTriggered: {
                aliasField.text = root.saved?.name || root.target.title
                address.text = root.saved?.address || ""
                notes.text = root.saved?.note || ""
                contactError.visible = false
                editor.open()
            }
        }
        MenuItem {
            visible: !!root.target.peer
            height: visible ? implicitHeight : 0
            text: root.blocked ? qsTr("Unblock user") : qsTr("Block user")
            onTriggered: Chat.personal(root.blocked ? "UNBLOCK" : "BLOCK",root.target.peer)
        }
        MenuItem {
            visible: !!root.target.peer && !!root.target.chat
            height: visible ? implicitHeight : 0
            text: qsTr("Clear history…")
            onTriggered: root.confirmHistory(false)
        }
        MenuItem {
            visible: !!root.target.peer && !!root.target.chat
            height: visible ? implicitHeight : 0
            text: qsTr("Delete chat…")
            onTriggered: root.confirmHistory(true)
        }
    }
    Dialog {
        id: editor
        objectName: "contactEditor"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(432,parent.width - 24)
        padding: 20
        modal: true
        title: root.saved ? qsTr("Edit contact") : qsTr("Add contact")
        background: Rectangle { color: root.theme.surface; radius: root.theme.radius; border.color: root.theme.border }
        contentItem: ColumnLayout {
            spacing: root.theme.gap
            Label { text: qsTr("Private to this account on this device"); color: root.theme.textMuted }
            Field { id: aliasField; Layout.fillWidth: true; placeholderText: qsTr("Contact name"); maximumLength: 80 }
            Field { id: address; Layout.fillWidth: true; placeholderText: qsTr("Address"); maximumLength: 300 }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 110
                TextArea {
                    id: notes
                    wrapMode: TextEdit.Wrap
                    placeholderText: qsTr("Notes")
                    selectByMouse: true
                    color: root.theme.text
                    background: Rectangle { color: root.theme.surfaceHover; radius: root.theme.radiusSm }
                }
            }
            Label { id: contactError; text: qsTr("Unable to update contact."); color: root.theme.danger }
            RowLayout {
                ActionButton {
                    visible: !!root.saved
                    text: qsTr("Remove")
                    kind: "quiet"
                    onClicked: {
                        if (Chat.saveContact(root.target.peer,{})) editor.close()
                        else contactError.visible = true
                    }
                }
                Item { Layout.fillWidth: true }
                ActionButton { kind: "quiet"; text: qsTr("Cancel"); onClicked: editor.close() }
                ActionButton {
                    kind: "primary"
                    text: qsTr("Save")
                    enabled: aliasField.text.trim().length > 0 && notes.text.length <= 2000
                    onClicked: {
                        if (Chat.saveContact(root.target.peer,{name: aliasField.text,address: address.text,note: notes.text})) editor.close()
                        else contactError.visible = true
                    }
                }
            }
        }
    }
    Dialog {
        id: historyDialog
        objectName: "clearChatDialog"
        property bool removing: false
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(424,parent.width - 24)
        modal: true
        padding: 20
        title: removing ? qsTr("Delete chat?") : qsTr("Clear history?")
        background: Rectangle { color: root.theme.surface; radius: root.theme.radius; border.color: root.theme.border }
        contentItem: ColumnLayout {
            spacing: root.theme.gap
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: historyDialog.removing ? qsTr("Remove this chat and its history from your list. New messages will start a fresh chat.") :
                    qsTr("Remove all messages from your history and keep this chat in your list.")
            }
            CheckBox {
                id: both
                objectName: "bothSides"
                Layout.fillWidth: true
                text: qsTr("Also %1 for %2").arg(historyDialog.removing ? qsTr("delete") : qsTr("clear")).arg(root.target.title)
                contentItem: Label {
                    leftPadding: both.indicator.width + 10
                    text: both.text
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    verticalAlignment: Text.AlignVCenter
                }
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ActionButton { kind: "quiet"; text: qsTr("Cancel"); onClicked: historyDialog.close() }
                ActionButton {
                    text: historyDialog.removing ? qsTr("Delete chat") : qsTr("Clear history")
                    kind: "danger"
                    onClicked: {
                        Chat.personal(historyDialog.removing ? "DELETE_CHAT" : "CLEAR",root.target.peer,both.checked)
                        historyDialog.close()
                    }
                }
            }
        }
    }
    signal chatsRequested()
    signal peopleRequested()
    signal meetingRequested()
    spacing: 0
    SpaceDirectory {
        id: directory
        controller: Chat
        onEnterChat: space => {
            if (root.people) root.chatsRequested()
            Chat.openConversation(space.id, space.title)
        }
    }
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
        Layout.preferredWidth: Math.min(308, Math.max(268, root.width * 0.27))
        color: root.theme.surface
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 14
            anchors.topMargin: 18
            spacing: root.theme.gap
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
            ActionButton {
                objectName: "spaceDirectory"
                Layout.fillWidth: true
                glyph: "people"
                readonly property int pending: Chat.spaces.reduce((n,s) => n + s.applicants.length, 0)
                text: qsTr("Groups & channels") + (pending ? "  ·  " + pending : "")
                onClicked: directory.showDirectory(0)
            }
            Label {
                visible: !root.people && recents.count === 0
                Layout.leftMargin: 6
                text: qsTr("Start a conversation")
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: root.theme.textDim
            }

            RowLayout {
                visible: root.people
                Layout.fillWidth: true
                ActionButton { Layout.fillWidth: true; text: qsTr("Everyone"); kind: root.savedOnly ? "quiet" : "selected"; onClicked: root.savedOnly = false }
                ActionButton { Layout.fillWidth: true; text: qsTr("Contacts"); kind: root.savedOnly ? "selected" : "quiet"; onClicked: root.savedOnly = true }
            }
            component Contact: ItemDelegate {
                id: contact
                required property var model
                property bool directory: false
                property bool local: false
                objectName: directory ? "person-" + peer : "recent-" + model.conversationId
                readonly property string spaceKind: directory ? "" : model.spaceKind
                readonly property string picture: directory ? "" : model.picture
                readonly property var peer: local ? Number(model.modelData) : directory ? model.userId : model.peerUserId
                readonly property string title: Chat.contacts[String(peer)]?.name || (local ? "" : directory ? model.displayName : model.title)
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: point => {
                        root.target = {peer: contact.peer,chat: contact.directory ? 0 : contact.model.conversationId,
                                       title: contact.title,kind: contact.spaceKind}
                        chatMenu.popup(contact,point.position.x,point.position.y)
                    }
                }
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
                    spacing: root.theme.gap
                    Image {
                        visible: !!contact.picture
                        source: contact.picture
                        Layout.preferredWidth: 44; Layout.preferredHeight: 44
                    }
                    Avatar {
                        visible: !contact.picture
                        name: contact.title
                        seed: contact.peer
                        presence: contact.directory && !contact.local ? contact.model.presence : -1
                    }
                    ColumnLayout {
                        spacing: root.theme.gapXs
                        Layout.fillWidth: true
                        RowLayout {
                            Layout.fillWidth: true
                            Glyph {
                                visible: !!contact.spaceKind
                                name: contact.spaceKind === "channel" ? "announce" : "people"
                                size: 16
                                color: root.theme.accent
                            }
                            Label {
                                Layout.fillWidth: true
                                font.pixelSize: 15
                                text: contact.title
                                textFormat: Text.PlainText
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Glyph {
                                visible: !contact.directory && Chat.pins.indexOf(String(contact.model.conversationId)) >= 0
                                name: "pin"; size: 14; color: root.theme.accent
                            }
                            Label {
                                visible: !contact.directory
                                text: contact.directory || !contact.model.lastTimestamp ? "" : Qt.formatTime(new Date(Number(contact.model.lastTimestamp)), "hh:mm")
                                color: root.theme.textDim
                                font.pixelSize: 11
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: Chat.blocked.indexOf(String(contact.peer)) >= 0 ? qsTr("Blocked") : contact.local ? (Chat.contacts[String(contact.peer)]?.address || qsTr("Saved contact")) : contact.directory ? "@" + contact.model.username + "  ·  " + root.theme.presenceText(contact.model.presence)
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
                                radius: root.theme.radiusSm
                                color: root.theme.primary
                                Label {
                                    id: badge
                                    color: "white"
                                    anchors.centerIn: parent
                                    font.pixelSize: 11
                                    text: contact.directory ? "" : contact.model.unread > 99 ? "99+" : contact.model.unread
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
                spacing: root.theme.gapXs
                delegate: Contact {}
                ScrollBar.vertical: ScrollBar {}
            }
            ListView {
                visible: root.people && root.savedOnly
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: Object.keys(Chat.contacts).filter(key => Chat.contacts[key].name.toLowerCase().includes(search.text.toLowerCase()))
                        .sort((a,b) => Chat.contacts[a].name.localeCompare(Chat.contacts[b].name))
                delegate: Contact { directory: true; local: true }
                ScrollBar.vertical: ScrollBar {}
                Label {
                    visible: parent.count === 0
                    width: parent.width
                    wrapMode: Text.Wrap
                    color: root.theme.textMuted
                    text: qsTr("Right-click someone in Everyone to add a contact.")
                }
            }
            ListView {
                id: directoryList
                visible: (root.people && !root.savedOnly) || (!root.people && recents.count === 0)
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: Chat.searchResults
                clip: true
                spacing: root.theme.gapXs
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
            visible: !Chat.canRead
            anchors.centerIn: parent
            spacing: root.theme.gapLg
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
            visible: Chat.canRead
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: root.theme.gapLg
                spacing: root.theme.gap
                Image {
                    visible: !!Chat.activeSpace.picture
                    source: Chat.activeSpace.picture || ""
                    Layout.preferredWidth: 46; Layout.preferredHeight: 46
                }
                Avatar { visible: !Chat.activeSpace.picture; name: Chat.activePeerName; seed: Chat.activePeerId; size: 46 }
                Glyph {
                    visible: !!Chat.activeSpace.id
                    name: Chat.activeSpace.channel ? "announce" : "people"
                    size: 17; color: root.theme.accent
                }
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
                        text: Chat.activePeerId ? root.theme.presenceText(Chat.activePeerPresence)
                            : Chat.activeSpace.count === 1 ? (Chat.activeSpace.channel ? qsTr("Channel  ·  1 subscriber") : qsTr("Group  ·  1 member"))
                            : Chat.activeSpace.id ? (Chat.activeSpace.channel ? qsTr("Channel  ·  %1 subscribers") : qsTr("Group  ·  %1 members")).arg(Chat.activeSpace.count)
                            : qsTr("Meeting chat")
                        color: Chat.activePeerId && Chat.activePeerPresence === 1 ? root.theme.success : root.theme.textMuted
                        font.pixelSize: 13
                    }
                }
                ActionButton {
                    visible: !!Chat.activeSpace.id
                    glyph: "people"
                    kind: "quiet"
                    hint: qsTr("Membership and permissions")
                    onClicked: directory.showDirectory(Chat.activeSpace.id)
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
        visible: root.showShared && Chat.canRead
        Layout.fillHeight: true
        Layout.preferredWidth: root.width < 920 ? 226 : 252
        onCloseRequested: root.showShared = false
    }
}
