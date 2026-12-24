import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs as FileDialogs
import "../theme"

Pane {
    id: root
    property string roleName
    property bool allowGroups: true
    property bool allowChannels: true
    signal closeRequested()
    function close() { closeRequested() }
    required property var controller
    property bool admin: false
    property var selectedId: 0
    property bool creating: false
    property bool submitting: false
    property bool channel: false
    property bool requests: false
    readonly property Theme theme: Theme {}
    readonly property var entries: {
        const query = search.text.trim().toLowerCase()
        return controller.spaces.filter(s => String(s.id) === query.replace(/^#/, "") ||
                                         (s.title + " " + s.ownerName).toLowerCase().includes(query))
    }
    readonly property var current: entries.find(s => s.id === selectedId) || entries[0] || ({})
    readonly property bool manage: !current.news && (admin || !!current.mine)
    signal enterChat(var space)
    FileDialogs.FileDialog {
        id: imagePicker
        property var roomId
        title: qsTr("Choose a conversation picture")
        nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.webp *.bmp)")]
        onAccepted: root.controller.spacePhoto(roomId, selectedFile)
    }

    function beginCreate(asChannel) {
        if (asChannel ? !allowChannels : !allowGroups) return
        creating = true
        channel = asChannel
        newTitle.clear()
        newTitle.forceActiveFocus()
    }
    function showDirectory(id) {
        search.clear()
        errorLabel.text = ""
        selectedId = id || 0
        creating = false
        requests = !!current.applicants?.length
        controller.spaceAction("LIST")
    }
    function act(action, person = 0, title = "") {
        errorLabel.text = ""
        if (action === "CREATE") {
            if (submitting || !title.trim() || !(channel ? allowChannels : allowGroups)) return
            submitting = true
        }
        controller.spaceAction(action, action === "CREATE" ? 0 : (current.id || 0), person, title.trim(), channel)
    }
    function ask(action, target, question) {
        confirm.action = action
        confirm.target = target
        confirm.chatId = current.id
        confirm.question = question
        confirm.open()
    }
    onCurrentChanged: {
        if (rename && (current.id !== rename.chatId || current.title !== rename.saved)) {
            rename.chatId = current.id || 0
            rename.saved = current.title || ""
            rename.text = rename.saved
        }
        if (!current.applicants?.length) requests = false
    }
    Connections {
        target: root.controller
        function onSpaceError(message) { root.submitting = false; errorLabel.text = message }
        function onSpaceCreated(id) {
            search.clear()
            root.submitting = false
            root.selectedId = id
            root.creating = false
            newTitle.clear()
            if (root.visible && !root.admin && root.current.id === id) {
                root.close()
                root.enterChat(root.current)
            }
        }
    }
    Timer {
        running: root.admin && root.visible && root.enabled
        interval: 5000
        repeat: true
        onTriggered: root.controller.spaceAction("LIST")
    }
    padding: admin ? theme.gapLg : theme.inset
    background: Rectangle { color: root.theme.surface; border.color: root.theme.border; radius: root.theme.radius }
    component Caption: Label {
        Layout.fillWidth: true
        color: root.theme.textMuted
        textFormat: Text.PlainText
        elide: Text.ElideRight
        font.pixelSize: 13
    }
    component Heading: Caption {
        color: root.theme.text
        font.pixelSize: 21
        font.weight: Font.DemiBold
    }
    component SmallButton: ActionButton {
        implicitHeight: 34
        font.pixelSize: 13
    }
    contentItem: ColumnLayout {
        spacing: root.theme.gapLg
        RowLayout {
            Heading { visible: !root.admin; text: qsTr("Groups & channels") }
            Caption {
                visible: !root.admin && !!root.roleName
                horizontalAlignment: Text.AlignRight
                text: root.roleName + (!root.allowGroups && !root.allowChannels ? qsTr(" · Join only")
                      : !root.allowChannels ? qsTr(" · Create groups only")
                      : !root.allowGroups ? qsTr(" · Create channels only") : "")
            }
            Caption {
                visible: root.admin
                text: qsTr("%1 conversations").arg(root.entries.length)
                font.weight: Font.DemiBold
            }
            ActionButton {
                visible: root.admin
                objectName: "adminSpaces"
                glyph: "refresh"
                kind: "quiet"
                hint: qsTr("Refresh groups and channels")
                onClicked: root.controller.spaceAction("LIST")
            }
            ActionButton {
                visible: !root.admin && (root.allowGroups || root.allowChannels)
                text: qsTr("Create")
                glyph: "plus"
                kind: "selected"
                objectName: "newSpace"
                onClicked: {
                    root.creating = true
                    root.channel = !root.allowGroups
                    newTitle.clear()
                    newTitle.forceActiveFocus()
                }
            }
            ActionButton { visible: !root.admin; glyph: "close"; kind: "quiet"; hint: qsTr("Close"); onClicked: root.close() }
        }
        Caption { id: errorLabel; visible: !!text; color: root.theme.danger; wrapMode: Text.Wrap }
        RowLayout {
            Layout.fillHeight: true
            spacing: root.theme.gapLg
            ColumnLayout {
                Layout.preferredWidth: Math.min(295, root.availableWidth * 0.35)
                Layout.maximumWidth: Layout.preferredWidth
                Layout.fillHeight: true
                spacing: root.theme.gap
                Field {
                    id: search
                    Layout.fillWidth: true
                    glyph: "search"
                    placeholderText: qsTr("Search by name or owner")
                    onTextEdited: root.creating = false
                }
                ListView {
                    id: directory
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 4
                    model: root.entries
                    ScrollBar.vertical: ScrollBar {}
                    delegate: ItemDelegate {
                        id: entry
                        required property var modelData
                        width: directory.width
                        height: 71
                        padding: 11
                        background: Rectangle {
                            color: !root.creating && root.current.id === entry.modelData.id ? root.theme.accentSoft
                                 : entry.hovered ? root.theme.surfaceHover : "transparent"
                            radius: root.theme.radiusSm
                        }
                        contentItem: RowLayout {
                            spacing: 10
                            Image {
                                visible: !!entry.modelData.picture
                                source: entry.modelData.picture
                                Layout.preferredWidth: 37; Layout.preferredHeight: 37
                            }
                            Glyph { name: entry.modelData.channel ? "announce" : "people"; color: root.theme.accent; size: 17 }
                            ColumnLayout {
                                spacing: 3
                                Caption { text: entry.modelData.title; color: root.theme.text; font.pixelSize: 15; font.bold: true }
                                Caption {
                                    text: {
                                        const s = entry.modelData
                                        const state = s.departing ? qsTr("Owner leaving") : s.archived ? qsTr("Archived") : s.applicants.length ? qsTr("%1 pending").arg(s.applicants.length)
                                                    : s.mine ? qsTr("Owner") : s.pending ? qsTr("Pending") : root.admin ? s.ownerName
                                                    : s.member ? (s.channel && s.writable ? qsTr("Writer") : qsTr("Joined")) : s.ownerName
                                        return (s.channel ? qsTr("Channel") : qsTr("Group")) + "  ·  " + state
                                    }
                                }
                            }
                        }
                        onClicked: {
                            root.creating = false
                            root.selectedId = modelData.id
                            root.requests = !!modelData.applicants.length
                            errorLabel.text = ""
                        }
                    }
                    Caption {
                        anchors.centerIn: parent
                        visible: directory.count === 0
                        text: search.text ? qsTr("No matches") : qsTr("No groups or channels yet")
                    }
                }
            }
            Rectangle { Layout.fillHeight: true; Layout.preferredWidth: 1; color: root.theme.border }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: root.theme.gapLg
                visible: root.creating || !root.current.id
                Heading { text: root.creating ? qsTr("Create a conversation") : qsTr("Groups and channels") }
                RowLayout {
                    visible: root.creating
                    ActionButton {
                        enabled: root.allowGroups
                        text: qsTr("Group"); glyph: "people"; kind: root.channel ? "secondary" : "selected"
                        onClicked: root.channel = false
                    }
                    ActionButton {
                        enabled: root.allowChannels
                        text: qsTr("Channel"); glyph: "live"; kind: root.channel ? "selected" : "secondary"
                        onClicked: root.channel = true
                    }
                }
                Caption {
                    wrapMode: Text.Wrap
                    text: !root.creating ? (root.admin ? qsTr("Choose a conversation to manage its owner and members.")
                                                      : root.allowGroups || root.allowChannels ? qsTr("Create a group for discussion or a channel for announcements.")
                                                      : qsTr("Your role can join existing conversations."))
                         : root.channel ? qsTr("You approve subscribers. Only you and the writers you choose can post.")
                                        : qsTr("You approve join requests. All approved members can post.")
                }
                Field {
                    id: newTitle
                    visible: root.creating
                    Layout.fillWidth: true
                    maximumLength: 80
                    placeholderText: root.channel ? qsTr("Channel name") : qsTr("Group name")
                    onAccepted: if (text.trim()) root.act("CREATE", 0, text)
                }
                RowLayout {
                    visible: root.creating
                    ActionButton {
                        text: root.channel ? qsTr("Create channel") : qsTr("Create group")
                        enabled: !root.submitting && !!newTitle.text.trim() && (root.channel ? root.allowChannels : root.allowGroups)
                        kind: "primary"
                        onClicked: root.act("CREATE", 0, newTitle.text)
                    }
                    ActionButton { text: qsTr("Cancel"); kind: "quiet"; onClicked: root.creating = false }
                }
                Item { Layout.fillHeight: true }
            }
            ColumnLayout {
                id: detail
                readonly property var s: root.current
                visible: !root.creating && !!s.id
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: root.theme.gap
                RowLayout {
                    Image {
                        visible: !!detail.s.picture
                        source: detail.s.picture || ""
                        Layout.preferredWidth: 44; Layout.preferredHeight: 44
                    }
                    Glyph { name: detail.s.channel ? "announce" : "people"; color: root.theme.accent; size: 19 }
                    Heading { text: detail.s.title || "" }
                    SmallButton {
                        visible: !!detail.s.mine || (root.admin && !!detail.s.news)
                        text: detail.s.picture ? qsTr("Change picture") : qsTr("Add picture")
                        glyph: "image"
                        onClicked: { imagePicker.roomId=detail.s.id; imagePicker.open() }
                    }
                    SmallButton {
                        visible: (!!detail.s.mine || (root.admin && !!detail.s.news)) && !!detail.s.picture
                        glyph: "close"; hint: qsTr("Remove picture")
                        onClicked: root.controller.spacePhoto(detail.s.id, "")
                    }
                }
                Caption {
                    visible: !!detail.s.departing
                    text: qsTr("Owner leaving · Transfer ownership to another member or ask the administrator to delete this chat.")
                    wrapMode: Text.Wrap
                    color: root.theme.danger
                }
                Caption {
                    text: (detail.s.count === 1 ? (detail.s.channel ? qsTr("Channel  ·  1 subscriber") : qsTr("Group  ·  1 member"))
                         : (detail.s.channel ? qsTr("Channel  ·  %1 subscribers") : qsTr("Group  ·  %1 members")).arg(detail.s.count || 0))
                          + "  ·  " + qsTr("Owner %1").arg(detail.s.ownerName || "") + "  ·  #" + detail.s.id
                }
                RowLayout {
                    visible: root.manage
                    Field {
                        id: rename
                        property var chatId: 0
                        property string saved
                        Layout.fillWidth: true
                        maximumLength: 80
                        placeholderText: qsTr("Name")
                    }
                    SmallButton {
                        enabled: rename.text.trim() !== "" && rename.text.trim() !== detail.s.title
                        text: qsTr("Rename")
                        onClicked: root.act("RENAME", 0, rename.text)
                    }
                }
                Caption {
                    visible: !root.manage
                    wrapMode: Text.Wrap
                    text: detail.s.news ? qsTr("All approved accounts subscribe automatically. Only server administrators can post.")
                        : detail.s.member ? (detail.s.writable ? qsTr("You can post here.") : qsTr("You are a read-only subscriber."))
                        : detail.s.pending ? qsTr("Pending · Waiting for the owner to approve your request.")
                        : qsTr("The owner must approve your request before you can read messages.")
                }
                RowLayout {
                    SmallButton {
                        visible: !root.admin
                        objectName: "openSpace"
                        text: detail.s.member ? qsTr("Open chat") : detail.s.pending ? qsTr("Cancel request") : qsTr("Request to join")
                        kind: detail.s.pending ? "secondary" : "primary"
                        onClicked: {
                            if (detail.s.member) { root.enterChat(detail.s); root.close() }
                            else root.act(detail.s.pending ? "CANCEL" : "APPLY")
                        }
                    }
                    SmallButton {
                        visible: !root.admin && !!detail.s.member && !detail.s.mine && !detail.s.news
                        text: qsTr("Leave")
                        onClicked: root.ask("LEAVE", 0, qsTr("Leave %1? You will need approval to return.").arg(detail.s.title))
                    }
                    SmallButton {
                        visible: !!detail.s.mine
                        text: detail.s.departing ? qsTr("Cancel departure") : qsTr("Step down")
                        onClicked: detail.s.departing ? root.act("STAY") : root.ask("STEP_DOWN",0,
                            qsTr("Ask the administrator to transfer or delete %1? You remain responsible until the handover.").arg(detail.s.title))
                    }
                    SmallButton {
                        visible: root.admin && !detail.s.news
                        kind: "danger"
                        text: qsTr("Delete permanently")
                        onClicked: root.ask("DELETE_SPACE",0,qsTr("Delete %1 and its messages for all members? This cannot be undone. The server audit history is retained.").arg(detail.s.title))
                    }
                    SmallButton {
                        visible: root.admin && !detail.s.news
                        text: detail.s.archived ? qsTr("Restore") : qsTr("Archive")
                        onClicked: detail.s.archived ? root.act("RESTORE")
                                 : root.ask("ARCHIVE", 0, qsTr("Archive %1? Members will lose access until you restore it.").arg(detail.s.title))
                    }
                }
                RowLayout {
                    visible: root.manage
                    SmallButton {
                        text: qsTr("Members (%1)").arg(detail.s.count || 0)
                        kind: root.requests ? "quiet" : "selected"
                        onClicked: root.requests = false
                    }
                    SmallButton {
                        text: qsTr("Requests (%1)").arg(detail.s.applicants?.length || 0)
                        kind: root.requests ? "selected" : "quiet"
                        onClicked: root.requests = true
                    }
                }
                Caption { visible: root.manage && root.requests && roster.count === 0; text: qsTr("No pending requests") }
                ListView {
                    id: roster
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: (root.requests ? detail.s.applicants : detail.s.members) || []
                    ScrollBar.vertical: ScrollBar {}
                    delegate: RowLayout {
                        id: person
                        required property var modelData
                        readonly property bool owner: modelData.id === detail.s.owner
                        width: roster.width
                        height: 61
                        spacing: 5
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Caption { text: person.modelData.name; color: root.theme.text; font.bold: true }
                            Caption {
                                text: "@" + person.modelData.username + (person.owner ? qsTr("  ·  Owner")
                                     : person.modelData.writer ? qsTr("  ·  Writer") : "")
                            }
                        }
                        SmallButton {
                            visible: root.requests && !root.admin
                            text: qsTr("Approve"); kind: "selected"
                            onClicked: root.act("APPROVE", person.modelData.id)
                        }
                        SmallButton {
                            visible: root.requests && !root.admin
                            text: qsTr("Decline")
                            onClicked: root.act("REJECT", person.modelData.id)
                        }
                        SmallButton {
                            visible: !root.requests && !person.owner && !root.admin && !!detail.s.channel
                            text: person.modelData.writer ? qsTr("Revoke writer") : qsTr("Make writer")
                            onClicked: root.act(person.modelData.writer ? "REVOKE" : "GRANT", person.modelData.id)
                        }
                        SmallButton {
                            visible: !root.requests && !person.owner
                            text: qsTr("Manage")
                            onClicked: options.popup(this,0,height + 4)
                            AppMenu {
                                id: options
                                AppMenuItem { glyph: "user";
                                    enabled: !person.modelData.bot
                                    text: qsTr("Transfer ownership…")
                                    onTriggered: root.ask("TRANSFER", person.modelData.id,
                                                 qsTr("Make %1 the owner of %2?").arg(person.modelData.name).arg(detail.s.title))
                                }
                                AppMenuItem { glyph: "exit"; destructive: true;
                                    text: qsTr("Remove member…")
                                    onTriggered: root.ask("REMOVE", person.modelData.id,
                                                 qsTr("Remove %1 from %2?").arg(person.modelData.name).arg(detail.s.title))
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    Dialog {
        id: confirm
        background: PanelSurface {}
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(root.width - 40, 400)
        property string action
        property string question
        property var target
        property var chatId
        modal: true
        title: qsTr("Confirm change")
        standardButtons: Dialog.Ok | Dialog.Cancel
        contentItem: Label { text: confirm.question; textFormat: Text.PlainText; wrapMode: Text.Wrap }
        onAccepted: root.controller.spaceAction(action, chatId, target)
    }
}
