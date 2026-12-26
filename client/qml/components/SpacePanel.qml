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
    signal newsRequested()
    function close() { closeRequested() }
    required property var controller
    property bool admin: false
    property var selectedId: 0
    property bool focusedRoom:false
    readonly property bool profileCard:focusedRoom && !creating && !manage
    readonly property real profileHeight:profileContent.implicitHeight+topPadding+bottomPadding
    readonly property bool browsing:!creating && !focusedRoom
    property var parentGroup:0
    property bool creating: false
    property bool submitting: false
    property bool channel: false
    property bool requests: false
    property int filterType:0
    readonly property Theme theme: Theme {}
    readonly property var entries: {
        const query = search.text.trim().toLowerCase()
        return controller.spaces.filter(s => !admin || filterType===0 || (filterType===2)===!!s.channel).filter(s => String(s.id) === query.replace(/^#/, "") ||
                                         (s.title + " " + s.ownerName + " @" + s.handle).toLowerCase().includes(query))
                         .sort((a,b)=>Number(b.invited)-Number(a.invited))
    }
    readonly property var current: entries.find(s => s.id === selectedId) || (!focusedRoom ? entries[0] : null) || ({})
    readonly property bool manage: !current.news && (admin || !!current.mine)
    signal enterChat(var space)
    FileDialogs.FileDialog {
        id: imagePicker
        property var roomId
        title: qsTr("Choose a conversation picture")
        nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.webp *.bmp)")]
        onAccepted: root.controller.spacePhoto(roomId, selectedFile)
    }

    function beginCreate(asChannel,parentId=0) {
        parentGroup=parentId
        initialUsers.clear()
        if (asChannel ? !allowChannels : !allowGroups) return
        creating = true
        channel = asChannel
        newHandle.clear()
        privateRoom.checked=false
        errorLabel.text=""
        newTitle.clear()
        newTitle.forceActiveFocus()
    }
    function showDirectory(id) {
        search.clear()
        errorLabel.text = ""
        focusedRoom=!!id && !admin
        selectedId = id || 0
        creating = false
        requests = !!current.applicants?.length
        controller.spaceAction("LIST")
    }
    function act(action, person = 0, title = "") {
        errorLabel.text = ""
        if (action === "CREATE") {
            if (submitting || !title.trim() || !(channel ? allowChannels : allowGroups)) return
            if (!newHandle.valid || !initialUsers.complete) { newHandle.forceActiveFocus(); return }
            submitting = true
            controller.spaceAction(action,0,0,title.trim(),channel,newHandle.text.trim(),privateRoom.checked,initialUsers.usernames,parentGroup)
            return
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
        ignoreUnknownSignals:true
        function onSpaceSaved(action) {
            if(action==="INVITE") { inviteName.clear(); inviteForm.close(); info.text=qsTr("Invitation sent") }
            if(action==="PROFILE") profileForm.close()
        }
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
    AppDialog {
        id:profileForm; parent:Overlay.overlay; anchors.centerIn:parent
        title:root.current.channel ? qsTr("Channel details") : qsTr("Group details")
        width:Math.min(450,parent.width-32)
        onOpened:{
            errorLabel.text=""
            profileTitle.text=root.current.title
            profileHandle.text=root.current.handle||""
            privateProfile.checked=!!root.current.hidden
        }
        contentItem:ColumnLayout {
            spacing:12
            Field { id:profileTitle; Layout.fillWidth:true; maximumLength:80; placeholderText:qsTr("Name") }
            SpaceIdentity { id:profileHandle; controller:root.controller; title:profileTitle.text; roomId:root.current.id || 0 }
            Toggle { id:privateProfile; visible:!root.current.parentGroup; text:checked ? qsTr("Private · invitation only") : qsTr("Public · discoverable") }
            Caption {
                text:privateProfile.checked ? qsTr("Hidden from search. Changing to private clears pending requests.") : qsTr("Anyone can find this conversation and request to join.")
                wrapMode:Text.Wrap
            }
            Caption { visible:!!text; text:errorLabel.text; color:root.theme.danger; wrapMode:Text.Wrap }
            RowLayout {
                Layout.alignment:Qt.AlignRight
                ActionButton { text:qsTr("Cancel"); onClicked:profileForm.close() }
                ActionButton {
                    kind:"primary"; text:qsTr("Save"); enabled:!!profileTitle.text.trim() && profileHandle.valid
                    onClicked:root.controller.spaceAction("PROFILE",root.current.id,0,profileTitle.text.trim(),!!root.current.channel,profileHandle.text.trim(),privateProfile.checked)
                }
            }
        }
    }
    AppDialog {
        id:inviteForm; parent:Overlay.overlay; anchors.centerIn:parent
        width:Math.min(414,parent.width-32); title:qsTr("Invite to %1").arg(root.current.title||"")
        onOpened:{ errorLabel.text=""; inviteName.clear(); inviteName.focusSearch() }
        contentItem:ColumnLayout {
            spacing:12
            UserSelector { id:inviteName; controller:root.controller; multiple:false; exclude:root.current.members||[]; Layout.fillWidth:true }
            Caption { text:qsTr("They can accept or decline in Groups & channels."); wrapMode:Text.Wrap }
            Caption { visible:!!text; text:errorLabel.text; color:root.theme.danger; wrapMode:Text.Wrap }
            RowLayout {
                Layout.alignment:Qt.AlignRight
                ActionButton { text:qsTr("Cancel"); onClicked:inviteForm.close() }
                ActionButton { kind:"primary"; text:qsTr("Send invite"); enabled:!!inviteName.text.trim(); onClicked:root.act("INVITE",0,inviteName.text) }
            }
        }
    }
    contentItem: ColumnLayout {
        spacing: root.profileCard ? 0 : root.theme.gapLg
        ColumnLayout {
            id:profileContent
            visible:root.profileCard
            Layout.fillWidth:true; spacing:12
            Item {
                Layout.fillWidth:true; implicitHeight:86
                Avatar {
                    anchors.centerIn:parent; size:82
                    name:root.current.title || ""; seed:Number(root.current.id || 0)
                    picture:root.current.picture || ""
                }
                ActionButton { anchors.right:parent.right; glyph:"close"; kind:"quiet"; hint:qsTr("Close"); onClicked:root.close() }
            }
            Heading { horizontalAlignment:Text.AlignHCenter; text:root.current.title || qsTr("Loading…") }
            Caption {
                horizontalAlignment:Text.AlignHCenter
                text:(root.current.channel ? qsTr("Channel · %1 subscribers") : qsTr("Group · %1 members")).arg(root.current.count || 0)
            }
            Caption {
                horizontalAlignment:Text.AlignHCenter; color:root.theme.accent
                text:(root.current.handle ? "@"+root.current.handle+"  ·  " : "")+
                    (root.current.hidden ? qsTr("Private") : qsTr("Public"))
            }
            Rectangle {
                Layout.fillWidth:true; implicitHeight:details.implicitHeight+24
                radius:12; color:root.theme.surfaceAlt
                ColumnLayout {
                    id:details; anchors.fill:parent; anchors.margins:12; spacing:6
                    Caption { text:qsTr("Owner · %1").arg(root.current.ownerName || ""); color:root.theme.text; font.bold:true }
                    Caption { text:membershipInfo.text; wrapMode:Text.Wrap; elide:Text.ElideNone }
                }
            }
            Caption { visible:!!errorLabel.text; text:errorLabel.text; color:root.theme.danger; wrapMode:Text.Wrap }
            RowLayout {
                visible:!!root.current.id && !root.current.news && !root.current.parentGroup
                ActionButton {
                    Layout.fillWidth:true
                    kind:root.current.member ? "danger" : root.current.pending ? "secondary" : "primary"
                    text:root.current.member ? (root.current.channel ? qsTr("Leave channel") : qsTr("Leave group"))
                        : root.current.invited ? qsTr("Accept invitation") : root.current.pending ? qsTr("Cancel request") : qsTr("Request to join")
                    onClicked: {
                        if (root.current.member) root.ask("LEAVE",0,qsTr("Leave %1? You will need approval to return.").arg(root.current.title))
                        else root.act(root.current.invited ? "ACCEPT_INVITE" : root.current.pending ? "CANCEL" : "APPLY")
                    }
                }
                ActionButton { visible:!!root.current.invited; text:qsTr("Decline"); onClicked:root.act("DECLINE_INVITE") }
            }
        }
        RowLayout {
            visible:!root.profileCard
            Heading { visible: !root.admin; text: root.creating ? (root.channel ? qsTr("New channel") : qsTr("New group")) : root.focusedRoom ? qsTr("Conversation settings") : qsTr("Groups & channels") }
            Caption {
                visible: !root.admin && root.browsing && !!root.roleName
                horizontalAlignment: Text.AlignRight
                text: root.roleName + (!root.allowGroups && !root.allowChannels ? qsTr(" · Join only")
                      : !root.allowChannels ? qsTr(" · Create groups only")
                      : !root.allowGroups ? qsTr(" · Create channels only") : "")
            }
            Repeater {
                model:root.admin?[qsTr("All"),qsTr("Groups"),qsTr("Channels")]:[]
                SmallButton {
                    required property int index
                    required property string modelData
                    text:modelData; kind:root.filterType===index?"selected":"quiet"
                    onClicked:{ root.filterType=index; root.requests=false; search.clear() }
                }
            }
            Caption {
                visible:root.admin; horizontalAlignment:Text.AlignRight
                text:qsTr("%1 conversations").arg(root.entries.length)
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
                visible: !root.admin && root.browsing && (root.allowGroups || root.allowChannels)
                text: qsTr("Create")
                glyph: "plus"
                kind: "selected"
                objectName: "newSpace"
                onClicked:root.beginCreate(!root.allowGroups)
            }
            ActionButton { visible: !root.admin; glyph: "close"; kind: "quiet"; hint: qsTr("Close"); onClicked: root.close() }
        }
        Caption { id:info; visible:!!text; color:root.theme.success; onTextChanged:if(text) clearInfo.restart() }
        Timer { id:clearInfo; interval:2400; onTriggered:info.text="" }
        Caption { id: errorLabel; visible: !root.profileCard && !!text; color: root.theme.danger; wrapMode: Text.Wrap }
        RowLayout {
            visible:!root.profileCard
            Layout.fillHeight: true
            spacing: root.theme.gapLg
            ColumnLayout {
                visible:root.browsing
                Layout.preferredWidth: Math.min(295, root.availableWidth * 0.35)
                Layout.maximumWidth: Layout.preferredWidth
                Layout.fillHeight: true
                spacing: root.theme.gap
                Field {
                    id: search
                    Layout.fillWidth: true
                    glyph: "search"
                    placeholderText: qsTr("Search name, @id or owner")
                    onTextEdited: root.creating = false
                }
                ListView {
                    MiddleScroll { view:directory }
                    id:directory
                    Layout.rightMargin:-14
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 4
                    model: root.entries
                    ScrollBar.vertical: ChatScrollBar {}
                    delegate: ItemDelegate {
                        id: entry
                        required property var modelData
                        width: directory.width-14
                        height: 68
                        padding: 11
                        background: Rectangle {
                            color: !root.creating && root.current.id === entry.modelData.id ? root.theme.accentSoft
                                 : entry.hovered ? root.theme.surfaceHover : "transparent"
                            radius: root.theme.radiusSm
                        }
                        contentItem: RowLayout {
                            spacing: 10
                            Avatar {
                                size:40; name:entry.modelData.title; seed:Number(entry.modelData.id)
                                picture:entry.modelData.picture || ""
                            }
                            ColumnLayout {
                                spacing: 3
                                RowLayout {
                                    spacing:6
                                    Glyph { name:entry.modelData.channel?"announce":"people"; color:root.theme.accent; size:15 }
                                    Caption { text:entry.modelData.title; color:root.theme.text; font.pixelSize:15; font.bold:true }
                                }
                                Caption {
                                    text: {
                                        const s = entry.modelData
                                        const state = s.invited ? qsTr("Invited") : s.departing ? qsTr("Owner leaving") : s.archived ? qsTr("Archived") : s.applicants.length ? qsTr("%1 pending").arg(s.applicants.length)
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
            Rectangle { visible:root.browsing; Layout.fillHeight: true; Layout.preferredWidth: 1; color: root.theme.border }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: root.theme.gapLg
                visible: root.creating || !root.current.id
                Heading { visible:!root.creating; text:qsTr("Groups and channels") }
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
                         : root.parentGroup ? qsTr("All multi-group members will be added automatically.")
                         : root.channel ? qsTr("You approve subscribers. Only you and the writers you choose can post.")
                                        : qsTr("You approve join requests. All approved members can post.")
                }
                Field {
                    id: newTitle
                    objectName:"newSpaceName"
                    visible: root.creating
                    Layout.fillWidth: true
                    maximumLength: 80
                    placeholderText: root.channel ? qsTr("Channel name") : qsTr("Group name")
                    onAccepted: if (text.trim()) root.act("CREATE", 0, text)
                }
                SpaceIdentity { id:newHandle; objectName:"newSpaceIdentity"; visible:root.creating; controller:root.controller; title:newTitle.text }
                UserSelector { id:initialUsers; objectName:"initialMembers"; visible:root.creating && !root.parentGroup; controller:root.controller; Layout.fillWidth:true }
                Toggle { id:privateRoom; objectName:"spacePrivacy"; visible:root.creating && !root.parentGroup; text:checked ? qsTr("Private · invitation only") : qsTr("Public · discoverable") }
                RowLayout {
                    visible: root.creating
                    Layout.alignment:Qt.AlignRight
                    ActionButton {
                        text: root.channel ? qsTr("Create channel") : qsTr("Create group")
                        enabled: initialUsers.complete && newHandle.valid && !root.submitting && !!newTitle.text.trim() && (root.channel ? root.allowChannels : root.allowGroups)
                        kind: "primary"
                        onClicked: root.act("CREATE", 0, newTitle.text)
                    }
                    ActionButton { text: qsTr("Cancel"); kind: "quiet"; onClicked: root.close() }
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
                    spacing:12
                    Avatar { size:54; name:detail.s.title||""; seed:Number(detail.s.id||0); picture:detail.s.picture||"" }
                    ColumnLayout {
                        Layout.fillWidth:true; spacing:3
                        Heading { text: detail.s.title || "" }
                        Caption {
                            text:(detail.s.handle ? "@"+detail.s.handle+"  ·  " : "")+
                                 (detail.s.hidden ? qsTr("Private") : qsTr("Public")) + "  ·  " +
                                 (detail.s.channel?qsTr("Channel"):qsTr("Group"))
                        }
                    }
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
                          + "  ·  " + qsTr("Owner %1").arg(detail.s.ownerName || "")
                }
                RowLayout {
                    visible: root.admin && root.manage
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
                        glyph:"edit"; text: qsTr("Rename")
                        onClicked: root.act("RENAME", 0, rename.text)
                    }
                }
                Caption {
                    id:membershipInfo
                    visible: !root.manage
                    wrapMode: Text.Wrap
                    text: detail.s.news ? qsTr("All approved accounts subscribe automatically. Only server administrators can post.")
                        : detail.s.member ? (detail.s.writable ? qsTr("You can post here.") : qsTr("You are a read-only subscriber."))
                        : detail.s.invited ? qsTr("The owner invited you to join.")
                        : detail.s.pending ? qsTr("Pending · Waiting for the owner to approve your request.")
                        : qsTr("The owner must approve your request before you can read messages.")
                }
                RowLayout {
                    SmallButton {
                        visible:root.admin && !!detail.s.news
                        glyph:"chat"; text:qsTr("Open Admin news"); kind:"selected"
                        onClicked:root.newsRequested()
                    }
                    SmallButton {
                        visible: !root.admin && !root.focusedRoom
                        objectName: "openSpace"
                        text: detail.s.invited ? qsTr("Accept invitation") : detail.s.member ? qsTr("Open chat") : detail.s.pending ? qsTr("Cancel request") : qsTr("Request to join")
                        kind: detail.s.pending ? "secondary" : "primary"
                        onClicked: {
                            if (detail.s.member) { root.enterChat(detail.s); root.close() }
                            else root.act(detail.s.invited ? "ACCEPT_INVITE" : detail.s.pending ? "CANCEL" : "APPLY")
                        }
                    }
                    SmallButton { visible:!!detail.s.invited; text:qsTr("Decline"); onClicked:root.act("DECLINE_INVITE") }
                    SmallButton { visible:!!detail.s.mine; glyph:"edit"; text:qsTr("Details"); onClicked:profileForm.open() }
                    SmallButton { visible:!!detail.s.mine && !detail.s.parentGroup; glyph:"plus"; text:qsTr("Invite"); onClicked:inviteForm.open() }
                    SmallButton {
                        visible: !root.admin && !!detail.s.member && !detail.s.mine && !detail.s.news && !detail.s.parentGroup
                        text: qsTr("Leave")
                        onClicked: root.ask("LEAVE", 0, qsTr("Leave %1? You will need approval to return.").arg(detail.s.title))
                    }
                    SmallButton {
                        visible: !!detail.s.mine && !detail.s.parentGroup
                        text: detail.s.departing ? qsTr("Cancel departure") : qsTr("Step down")
                        onClicked: detail.s.departing ? root.act("STAY") : root.ask("STEP_DOWN",0,
                            qsTr("Ask the administrator to transfer or delete %1? You remain responsible until the handover.").arg(detail.s.title))
                    }
                    SmallButton {
                        visible: root.admin && !detail.s.news
                        kind:"quiet"; glyph:"trash"; ink:root.theme.danger
                        text: qsTr("Delete permanently")
                        onClicked: root.ask("DELETE_SPACE",0,qsTr("Delete %1 and its messages for all members? This cannot be undone. The server audit history is retained.").arg(detail.s.title))
                    }
                    SmallButton {
                        visible: root.admin && !detail.s.news
                        glyph:detail.s.archived?"refresh":"folder"; kind:"quiet"
                        text: detail.s.archived ? qsTr("Restore") : qsTr("Archive")
                        onClicked: detail.s.archived ? root.act("RESTORE")
                                 : root.ask("ARCHIVE", 0, qsTr("Archive %1? Members will lose access until you restore it.").arg(detail.s.title))
                    }
                }
                Rectangle { visible:root.manage; Layout.fillWidth:true; implicitHeight:1; color:root.theme.border }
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
                    MiddleScroll { view:roster }
                    id:roster
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: (root.requests ? detail.s.applicants : detail.s.members) || []
                    ScrollBar.vertical: ChatScrollBar {}
                    delegate: RowLayout {
                        id: person
                        required property var modelData
                        readonly property bool owner: modelData.id === detail.s.owner
                        width: roster.width-10
                        height: 61
                        spacing: 9
                        Avatar {
                            size:36; name:person.modelData.name || ""; seed:Number(person.modelData.id)
                            userId:person.modelData.id
                        }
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
                            visible: !root.requests && !person.owner && !detail.s.parentGroup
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
    AppDialog {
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
        confirmLabel:qsTr("Confirm")
        contentItem: Label { text: confirm.question; textFormat: Text.PlainText; wrapMode: Text.Wrap }
        onAccepted: root.controller.spaceAction(action, chatId, target)
    }
}
