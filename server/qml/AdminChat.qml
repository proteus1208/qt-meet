import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "components"
import "theme"

Rectangle {
    id: root
    objectName: "adminChat"
    readonly property Theme theme: Theme {}
    property var inbox: []
    property var peer: 0
    property var history: []
    property var drafts: ({})
    property bool older: false
    property bool loading: false
    readonly property bool active: visible && Admin.running
    readonly property var recipients: {
        const query = search.text.trim().toLowerCase().replace(/^@/,"")
        const contacts = Admin.onlineUsers.filter(u => u.approved &&
                    (u.name + " " + u.username).toLowerCase().includes(query))
        const last = new Map(inbox.map(row => [row.peer,row]))
        return contacts.map(u => ({user: u, chat: last.get(u.id)}))
                       .sort((a,b) => (b.chat?.time || 0) - (a.chat?.time || 0))
    }
    readonly property var current: Admin.onlineUsers.find(u => u.id === peer && u.approved)
    color: theme.surface
    border.color: theme.border
    radius: theme.radius
    function selectPeer(id) {
        if (!id || !Admin.running) return
        if (peer) drafts[peer] = composer.text
        peer = id
        composer.text = drafts[peer] || ""
        history = []
        older = false
        loading = true
        Admin.loadThread(id)
        composer.forceActiveFocus()
    }
    function submit() {
        if (!current || !composer.text.trim() || composer.length > 8192) return
        if (Admin.sendDirect(peer,composer.text)) {
            composer.clear()
            delete drafts[peer]
            Admin.loadThread(peer)
            Admin.loadInbox()
            composer.forceActiveFocus()
        }
    }
    onActiveChanged: if (active) {
        Admin.loadInbox()
        if (peer) Admin.loadThread(peer)
    }
    Timer { running: root.active; repeat: true; interval: 1800; onTriggered: Admin.loadInbox() }
    Connections {
        target: Admin
        function onRunningChanged() {
            if (!Admin.running) {
                root.peer = 0
                root.drafts = ({})
                root.inbox = []
                root.history = []
                composer.clear()
                search.clear()
            }
        }
        function onInboxReady(rows) {
            if (!root.active || JSON.stringify(rows) === JSON.stringify(root.inbox)) return
            const previous = root.inbox.find(r => r.peer === root.peer)
            const latest = rows.find(r => r.peer === root.peer)
            root.inbox = rows
            if (root.peer && !root.loading && (latest?.lastId !== previous?.lastId || latest?.preview !== previous?.preview))
                Admin.loadThread(root.peer)
        }
        function onThreadReady(id,before,rows) {
            if (id !== root.peer) return
            root.loading = false
            const offset = list.contentHeight - list.contentY
            root.older = rows.length === 60
            root.history = before ? rows.concat(root.history) : rows
            Qt.callLater(function() {
                if (before) list.contentY = list.contentHeight - offset
                else list.positionViewAtEnd()
            })
        }
    }
    RowLayout {
        anchors.fill: parent
        anchors.margins: 1
        spacing: 0
        ColumnLayout {
            Layout.preferredWidth: Math.min(310,root.width * 0.35)
            Layout.maximumWidth: Layout.preferredWidth
            Layout.fillHeight: true
            Layout.margins: 10
            spacing: 10
            Field {
                id: search
                enabled: Admin.running
                glyph: "search"
                placeholderText: qsTr("Find a user…")
                Layout.fillWidth: true
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 3
                model: root.recipients
                ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    id: contact
                    required property var modelData
                    readonly property var person: modelData.user
                    width: ListView.view.width
                    height: 66
                    padding: 10
                    onClicked: root.selectPeer(person.id)
                    background: Rectangle {
                        radius: root.theme.radiusSm
                        color: root.peer === contact.person.id ? root.theme.accentSoft
                             : contact.hovered ? root.theme.surfaceHover : "transparent"
                    }
                    contentItem: RowLayout {
                        spacing: 11
                        Rectangle {
                            width: 38; height: 38; radius: 19
                            color: root.theme.primary
                            Label { anchors.centerIn: parent; text: contact.person.name.slice(0,1).toUpperCase(); font.bold: true; color: "white" }
                            Rectangle {
                                anchors.bottom: parent.bottom; anchors.right: parent.right
                                width: 11; height: 11; radius: 6
                                color: root.theme.success; border.color: root.theme.surface; border.width: 2
                                visible: !!contact.person.online
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3
                            Label {
                                Layout.fillWidth: true; elide: Text.ElideRight; textFormat: Text.PlainText
                                text: contact.person.name; font.weight: Font.DemiBold; color: root.theme.text
                            }
                            Label {
                                Layout.fillWidth: true; elide: Text.ElideRight; textFormat: Text.PlainText
                                text: contact.modelData.chat?.preview || "@" + contact.person.username
                                maximumLineCount: 1; font.pixelSize: 12; color: root.theme.textMuted
                            }
                        }
                        Rectangle {
                            visible: root.peer !== contact.person.id && !!contact.modelData.chat?.unread
                            width: Math.max(20,badge.width + 10); height: 20; radius: 10; color: root.theme.primary
                            Label { id: badge; anchors.centerIn: parent; color: "white"; font.pixelSize: 12; text: contact.modelData.chat?.unread || "" }
                        }
                    }
                }
                Label {
                    visible: !parent.count
                    anchors.centerIn: parent
                    text: qsTr("No users found")
                    color: root.theme.textMuted
                }
            }
        }
        Rectangle { Layout.fillHeight: true; width: 1; color: root.theme.border }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Column {
                visible: !root.current
                anchors.centerIn: parent
                spacing: 14
                Glyph { anchors.horizontalCenter: parent.horizontalCenter; name: "chat"; size: 40; color: root.theme.accent }
                Label {
                    text: Admin.running ? qsTr("Choose a user to message privately") : qsTr("Start the service to send messages")
                    color: root.theme.textMuted
                }
            }
            ColumnLayout {
                visible: !!root.current
                anchors.fill: parent
                spacing: 0
                RowLayout {
                    Layout.margins: 16
                    Label {
                        Layout.fillWidth: true; elide: Text.ElideRight; textFormat: Text.PlainText
                        text: root.current?.name || ""; color: root.theme.text; font.pixelSize: 17; font.bold: true
                    }
                    Glyph { name: "lock"; size: 15; color: root.theme.textDim }
                    Label { text: qsTr("Direct message"); color: root.theme.textDim; font.pixelSize: 12 }
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: root.theme.bg
                    ListView {
                        id: list
                        objectName: "adminMessages"
                        anchors.fill: parent
                        anchors.margins: 12
                        clip: true
                        spacing: 6
                        model: root.history
                        ScrollBar.vertical: ScrollBar {}
                        header: Item {
                            width: list.width
                            height: root.older ? 44 : 0
                            ActionButton {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: qsTr("Earlier messages"); kind: "quiet"
                                visible: root.older
                                enabled: !root.loading
                                implicitHeight: 36
                                onClicked: {
                                    root.loading = true
                                    Admin.loadThread(root.peer, root.history[0].id)
                                }
                            }
                        }
                        delegate: Item {
                            id: msg
                            required property var modelData
                            width: list.width
                            height: bubble.height
                            Rectangle {
                                id: bubble
                                x: msg.modelData.mine ? msg.width - width - 5 : 5
                                width: Math.min(msg.width * 0.8,Math.max(96,body.implicitWidth+28))
                                height: body.height + 35
                                radius: 13
                                color: msg.modelData.mine ? root.theme.accentSoft : root.theme.surface
                                Label {
                                    id: body
                                    x: 14; y: 9
                                    width: parent.width - 28
                                    text: msg.modelData.deleted ? qsTr("Message deleted") : [msg.modelData.text,msg.modelData.file].filter(Boolean).join("\n")
                                    color: root.theme.text
                                    wrapMode: Text.Wrap
                                    textFormat: Text.PlainText
                                    font.italic: msg.modelData.deleted
                                }
                                Label {
                                    anchors.right: parent.right; anchors.rightMargin: 11
                                    anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                                    text: Qt.formatDateTime(new Date(msg.modelData.time),"MMM d, hh:mm")
                                    color: root.theme.textMuted; font.pixelSize: 10
                                }
                            }
                        }
                        Label {
                            anchors.centerIn: parent; visible: !list.count && !root.loading
                            text: qsTr("Only this user will receive your message."); color: root.theme.textDim
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.margins: 12
                    Field {
                        id: composer
                        objectName: "directComposer"
                        Layout.fillWidth: true
                        maximumLength: 8192
                        placeholderText: qsTr("Message as Admin…")
                        onAccepted: root.submit()
                    }
                    ActionButton {
                        kind: "primary"; glyph: "send"; hint: qsTr("Send privately")
                        enabled: !!composer.text.trim() && !!root.current
                        onClicked: root.submit()
                    }
                }
            }
        }
    }
}
