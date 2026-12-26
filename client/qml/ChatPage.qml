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
    readonly property bool narrow: width < 730
    property bool showDirectory: false
    readonly property bool listOnly: narrow && (showDirectory || !Chat.canRead)
    function showThread() { showDirectory = false; showShared = false; thread.focusInput() }
    property bool people: false
    property var folderId:0
    readonly property var folders:bundles.groups.filter(g=>g.mine || g.following)
    readonly property var folder:folders.find(g=>g.id===folderId) || null
    property var tabContext:0
    readonly property var conversationTabs: {
        const peer=Chat.activePeerId
        const room=Chat.activeConversationId
        const account=Session.account
        if (account.adminId && (peer===account.adminId || room===account.newsId))
            return [{id:account.newsId,title:qsTr("Admin news"),channel:true},{peer:account.adminId,title:qsTr("Admin")}]
        const group=peer ? folders.find(g=>g.id===tabContext && g.tabs?.some(p=>p.id===peer))
            : folders.find(g=>g.id===Chat.activeSpace.parentGroup) || folders.find(g=>g.chats.includes(room))
        if (!group) return []
        const tabs=Chat.spaces.filter(s=>s.member && group.chats.includes(s.id)).map(s=>({id:s.id,title:s.title,channel:s.channel,parent:group.id}))
        for (const p of group.tabs||[]) if (p.id!==Session.userId) tabs.push({peer:p.id,title:p.display_name,parent:group.id})
        return tabs
    }
    property real contactsWidth: 0
    property real sharedWidth: 0
    readonly property bool overlayShared: width < 960
    readonly property real paneSize: Math.max(242,Math.min(contactsWidth || Math.min(320,Math.max(280,width*0.28)),width-(showShared && !overlayShared ? 660 : 410)))
    readonly property real sideSize: Math.max(235,Math.min(sharedWidth || 288,width-(overlayShared ? 375 : paneSize+400)))
    PersonCard { id: profile; onMessageRequested:root.messagePeer(peer,displayName); onCreditRequested: credits.openForPeer(); onEditRequested: root.editContact(Chat.activePeerId,Chat.activePeerName); onGiftRequested: gifts.openFor(Chat.activePeerId, Chat.activePeerName) }
    PersonCard {
        id: mentionCard
        objectName:"mentionProfile"
        onMessageRequested:root.messagePeer(peer,displayName)
        onCreditRequested:credits.openForPeer(peer,displayName)
        onEditRequested:root.editContact(peer,displayName)
        onGiftRequested:gifts.openFor(peer,displayName)
    }
    Connections {
        target:Chat
        function onMentionFound(uid,name,presence) {
            mentionCard.peer=uid
            mentionCard.displayName=name
            mentionCard.status=presence
            mentionCard.open()
        }
    }
    GiftPicker { id: gifts }
    Popup {
        id: credits
        property var recipient: 0
        property string person
        property bool sending: false
        readonly property int percent: Session.account.creditFee ?? 2
        readonly property double units: Math.round(Number(amount.text)*100)
        readonly property double fee: Math.floor((units*percent+50)/100)
        property string error
        function openForPeer(id,name) {
            recipient=id || Chat.activePeerId
            person=name || Chat.activePeerName
            amount.clear()
            error=""
            open()
        }
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(406,parent.width-24)
        padding: 22
        background: PanelSurface {}
        onOpened: amount.forceActiveFocus()
        closePolicy: sending ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside
        Connections {
            target: Session
            function onAccountResult(message,failed) {
                if (!credits.sending) return
                credits.sending=false
                if (failed) credits.error=message
                else credits.close()
            }
        }
        contentItem: ColumnLayout {
            spacing: 15
            Label { text: qsTr("Send credits"); font.pixelSize: 21; font.bold: true }
            RowLayout {
                spacing: 12
                Avatar { name: credits.person; userId:credits.recipient; seed: credits.recipient; size: 44 }
                ColumnLayout {
                    spacing: 3
                    Label { text: credits.person; textFormat: Text.PlainText; elide: Text.ElideRight; Layout.fillWidth:true; font.weight: Font.DemiBold }
                    Label { text: qsTr("Account #%1").arg(credits.recipient); color: root.theme.textMuted; font.pixelSize: 12 }
                }
            }
            Field {
                id: amount
                objectName: "creditAmount"
                Layout.fillWidth: true
                placeholderText: qsTr("Amount in credits")
                maximumLength: 13
                validator: RegularExpressionValidator { regularExpression: /[0-9]{1,10}([.][0-9]{1,2})?/ }
                onTextChanged: credits.error=""
                enabled: !credits.sending
            }
            RowLayout {
                Coin { size: 18 }
                Label {
                    text: qsTr("%1 credits available").arg(Session.account.credits || 0)
                    color: Number(amount.text)>(Session.account.credits || 0) ? root.theme.danger : root.theme.textMuted
                }
            }
            Label {
                text: credits.error || qsTr("Fee %1% · %2 credits\n%3 receives %4 credits").arg(credits.percent).arg((credits.fee/100).toFixed(2)).arg(credits.person).arg((Math.max(0,credits.units-credits.fee)/100).toFixed(2))
                color: credits.error ? root.theme.danger : root.theme.textMuted
                font.pixelSize:13; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
            }
            RowLayout {
                Layout.fillWidth: true
                ActionButton { Layout.fillWidth: true; text: qsTr("Cancel"); enabled: !credits.sending; onClicked: credits.close() }
                ActionButton {
                    objectName: "confirmCredits"
                    Layout.fillWidth: true
                    kind: "primary"
                    glyph:"coin"
                    text: credits.sending ? qsTr("Sending…") : amount.acceptableInput ? qsTr("Send %1").arg(amount.text) : qsTr("Send")
                    enabled: !credits.sending && !Session.accountBusy && amount.acceptableInput && credits.units>credits.fee && Number(amount.text)<=Math.min(1000000000,Session.account.credits || 0)
                    onClicked: {
                        credits.sending=true
                        Session.accountAction({op:"SEND_CREDITS",price:credits.percent+1,recipient:credits.recipient,hundredths:credits.units})
                    }
                }
            }
        }
    }
    function editContact(peer,title) {
        target = {peer: peer, title: title, chat: 0, kind: ""}
        aliasField.text = saved?.name || title
        address.text = saved?.address || ""
        notes.text = saved?.note || ""
        contactError.visible = false
        editor.open()
    }
    property var searchRoom: 0
    property string searchTitle: ""
    readonly property bool searching: !people && (searchRoom !== 0 || search.text.trim().length > 0)
    function openSender(receipt) {
        if (!receipt || !receipt.sender_id) return
        mentionCard.peer=receipt.sender_id
        mentionCard.displayName=receipt.sender
        mentionCard.status=0
        mentionCard.open()
    }
    function messagePeer(peer,name) {
        chatsRequested()
        if(!peer) return
        folderId=0
        if (people) chatsRequested()
        closeSearch()
        Chat.openConversationWith(peer,name)
        showThread()
        Qt.callLater(thread.focusInput)
    }
    function closeSearch() {
        searchRoom = 0
        search.clear()
        if (people) findPeople()
    }
    function searchWithin() {
        showDirectory = true
        if (people) chatsRequested()
        searchRoom = Chat.activeConversationId
        searchTitle = Chat.activePeerName || ""
        search.forceActiveFocus()
        search.selectAll()
    }
    Shortcut {
        sequences: [StandardKey.Find]
        enabled: root.visible
        onActivated: {
            if (Chat.canRead && Chat.activeConversationId) root.searchWithin()
            else search.forceActiveFocus()
        }
    }
    property var target: ({peer: 0, chat: 0, title: "", kind: ""})
    readonly property var saved: Chat.contacts[String(target.peer)]
    readonly property bool adminTarget: !!target.peer && target.peer===Session.account.adminId
    readonly property bool blocked: Chat.blocked.indexOf(String(target.peer)) !== -1
    readonly property int rank: Chat.pins.indexOf(String(target.chat))
    function confirmHistory(removing) {
        historyDialog.removing = removing
        both.checked = false
        historyDialog.open()
    }
    AppMenu {
        id: chatMenu
        objectName: "chatContext"
        width: 235
        AppMenuItem { glyph: "chat";
            text: qsTr("Open chat")
            onTriggered: {
                if (root.target.peer) Chat.openConversationWith(root.target.peer,root.target.title)
                else Chat.openConversation(root.target.chat,root.target.title)
                root.showThread()
            }
        }
        AppMenuItem {
            property string key:root.target.peer ? "p"+root.target.peer : "c"+root.target.chat
            glyph:"announce"
            text:Chat.important.includes(key) ? qsTr("Remove important") : qsTr("Mark important")
            onTriggered:Chat.toggleImportant(key)
        }
        AppMenuItem { glyph: "pin";
            visible: !!root.target.chat
            height: visible ? implicitHeight : 0
            text: root.rank < 0 ? qsTr("Pin chat") : qsTr("Unpin chat")
            onTriggered: Chat.movePin(root.target.chat,root.rank < 0 ? 0 : -1)
        }
        AppMenuItem { glyph: "up";
            visible: root.rank > 0
            height: visible ? implicitHeight : 0
            text: qsTr("Move pin up")
            onTriggered: Chat.movePin(root.target.chat,root.rank - 1)
        }
        AppMenuItem { glyph: "down";
            visible: root.rank >= 0 && root.rank + 1 < Chat.pins.length
            height: visible ? implicitHeight : 0
            text: qsTr("Move pin down")
            onTriggered: Chat.movePin(root.target.chat,root.rank + 1)
        }
        AppMenuItem { glyph: "people";
            visible: !!root.target.kind
            height: visible ? implicitHeight : 0
            text: root.target.kind === "group" ? qsTr("Group details") : qsTr("Channel details")
            onTriggered: directory.showDirectory(root.target.chat)
        }
        AppMenuItem { glyph: "user";
            visible: !!root.target.peer && !root.adminTarget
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
        AppMenuItem { glyph: "block";
            visible: !!root.target.peer && !root.adminTarget
            height: visible ? implicitHeight : 0
            text: root.blocked ? qsTr("Unblock user") : qsTr("Block user")
            onTriggered: Chat.personal(root.blocked ? "UNBLOCK" : "BLOCK",root.target.peer)
        }
        AppMenuItem { glyph: "refresh";
            visible: !!root.target.peer && !!root.target.chat && !root.adminTarget
            height: visible ? implicitHeight : 0
            text: qsTr("Clear history…")
            onTriggered: root.confirmHistory(false)
        }
        AppMenuItem { glyph: "trash"; destructive: true;
            visible: !!root.target.peer && !!root.target.chat && !root.adminTarget
            height: visible ? implicitHeight : 0
            text: qsTr("Delete chat…")
            onTriggered: root.confirmHistory(true)
        }
    }
    AppDialog {
        id: editor
        objectName: "contactEditor"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(432,parent.width - 24)
        padding: 20
        modal: true
        title: root.saved ? qsTr("Edit contact") : qsTr("Add contact")
        background: PanelSurface { color: root.theme.surface; radius: root.theme.radius; border.color: root.theme.border }
        contentItem: ColumnLayout {
            spacing: root.theme.gap
            Label { text: qsTr("Private to this account on this device"); color: root.theme.textMuted }
            Field { id: aliasField; Layout.fillWidth: true; placeholderText: qsTr("Contact name"); maximumLength: 80 }
            Field { id: address; Layout.fillWidth: true; placeholderText: qsTr("Address"); maximumLength: 300 }
            ScrollView {
                ScrollBar.vertical: ChatScrollBar {}
                Layout.fillWidth: true
                Layout.preferredHeight: 110
                TextArea {
                    id: notes
                    ContextMenu.menu: EditMenu { editor:notes }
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
    AppDialog {
        id: historyDialog
        objectName: "clearChatDialog"
        property bool removing: false
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(424,parent.width - 24)
        modal: true
        padding: 20
        title: removing ? qsTr("Delete chat?") : qsTr("Clear history?")
        background: PanelSurface { color: root.theme.surface; radius: root.theme.radius; border.color: root.theme.border }
        contentItem: ColumnLayout {
            spacing: root.theme.gap
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: historyDialog.removing ? qsTr("Remove this chat and its history from your list. New messages will start a fresh chat.") :
                    qsTr("Remove all messages from your history and keep this chat in your list.")
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: root.theme.textMuted
                text: qsTr("Server administrators can still read the messages in Audit.")
            }
            AppCheckBox {
                id: both
                objectName: "bothSides"
                Layout.fillWidth: true
                text: qsTr("Also %1 for %2").arg(historyDialog.removing ? qsTr("delete") : qsTr("clear")).arg(root.target.title)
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
    MultiGroups {
        id:bundles
        onNewChild:(id,channel)=>directory.createChild(channel,id)
        onChoose:space=>{ if(space.member) directory.enterChat(space); else directory.showDirectory(space.id) }
    }
    SpaceDirectory {
        id: directory
        controller: Chat
        onEnterChat: space => {
            if (root.people) root.chatsRequested()
            root.closeSearch()
            Chat.openConversation(space.id, space.title)
            root.showThread()
        }
    }
    function findPeople() {
        search.forceActiveFocus()
        search.selectAll()
        Chat.searchUsers(search.text)
    }
    onPeopleChanged: {
        searchRoom = 0
        search.clear()
        Chat.searchUsers("")
    }

    Rectangle {
        Layout.fillHeight: true
        visible: root.listOnly || (!root.narrow && !(root.overlayShared && root.showShared))
        Layout.fillWidth: root.narrow
        Layout.preferredWidth: root.paneSize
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
                    text: qsTr("Chats")
                    font.pixelSize: 25
                    font.weight: Font.DemiBold
                }
                ActionButton {
                    objectName: "spaceDirectory"
                    implicitHeight: 36
                    glyph: "people"; kind: "quiet"
                    hint: qsTr("Browse groups and channels")
                    onClicked: directory.showDirectory(0)
                    Rectangle {
                        readonly property int requests: Chat.spaces.reduce((n,s) => n+s.applicants.length+(s.invited ? 1 : 0),0)
                        visible: requests > 0
                        width: 9; height: 9; radius: 5; color: root.theme.accent
                        anchors.right: parent.right
                    }
                }
                ActionButton {
                    implicitHeight: 36
                    kind: "selected"
                    glyph: "plus"
                    hint: qsTr("New conversation")
                    onClicked: creation.popup(this,0,height+4)
                    AppMenu {
                        id: creation
                        AppMenuItem { glyph: "people"; text: qsTr("New group"); visible: !!Session.account.permissions?.can_group; onTriggered: directory.createNew(false) }
                        AppMenuItem { glyph: "announce"; text: qsTr("New channel"); visible: !!Session.account.permissions?.can_channel; onTriggered: directory.createNew(true) }
                        AppMenuItem { glyph:"folder"; text:qsTr("New multi-group"); onTriggered:bundles.createNew() }
                        AppMenuItem { glyph:"search"; text:qsTr("Find multi-groups"); onTriggered:bundles.browse(0) }
                        AppMenuItem { glyph: "search"; text: qsTr("Find groups & channels"); onTriggered: directory.showDirectory(0) }
                    }
                }
            }
            Field {
                id: search
                objectName: "search"
                glyph: "search"
                font.pixelSize: 14
                Layout.preferredHeight: 43
                Layout.fillWidth: true
                placeholderText: root.people ? qsTr("Search people") : root.searchRoom ?
                                 qsTr("Search in this chat") : qsTr("Chats, #ID or messages")
                maximumLength: 128
                rightPadding: 40
                onTextEdited: if (root.people) Chat.searchUsers(text)
                Keys.onEscapePressed: root.closeSearch()
                onAccepted: if (root.searching) results.openFirst()
                ActionButton {
                    anchors.right: parent.right
                    anchors.rightMargin: 5
                    anchors.verticalCenter: parent.verticalCenter
                    objectName: "searchClose"
                    visible: !!search.text || !!root.searchRoom
                    implicitHeight: 31
                    kind: "quiet"
                    glyph: "close"
                    hint: qsTr("Clear search")
                    onClicked: root.closeSearch()
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !root.searchRoom
                spacing: 4
                ActionButton {
                    objectName: "recentTab"
                    Layout.fillWidth: true; Layout.preferredWidth: 1; implicitHeight: 34
                    text: qsTr("Recent"); kind: root.people ? "quiet" : "selected"
                    onClicked: root.chatsRequested()
                }
                ActionButton {
                    objectName: "nav1"
                    Layout.fillWidth: true; Layout.preferredWidth: 1; implicitHeight: 34
                    text: qsTr("Contacts"); kind: root.people ? "selected" : "quiet"
                    onClicked: root.peopleRequested()
                }
            }
            ListView {
                id:tabs
                visible:!root.people && !root.searching && root.folders.length>0
                Layout.fillWidth:true; Layout.preferredHeight:36
                orientation:ListView.Horizontal; boundsBehavior:Flickable.StopAtBounds
                clip:true; spacing:4
                model:[{id:0,title:qsTr("All")}].concat(root.folders)
                WheelHandler {
                    onWheel:event=>tabs.contentX=Math.max(0,Math.min(tabs.contentWidth-tabs.width,tabs.contentX-event.angleDelta.y/2))
                }
                delegate:ActionButton {
                    required property var modelData
                    required property int index
                    text:modelData.title || ""
                    width:Math.min(implicitWidth,tabs.width*0.72); height:34
                    kind:(root.folder?.id||0)===modelData.id?"selected":"quiet"
                    onClicked:{
                        if (modelData.id && root.folderId===modelData.id) {
                            bundles.browse(modelData.id)
                        }
                        root.folderId=modelData.id
                        tabs.positionViewAtIndex(index,ListView.Contain)
                    }
                }
            }
            ChatSearchPane {
                id: results
                visible: root.searching
                Layout.rightMargin:-12
                Layout.fillWidth: true
                Layout.fillHeight: true
                term: search.text.trim()
                room: root.searchRoom
                roomTitle: root.searchTitle
                onClearScope: {
                    root.searchRoom = 0
                    search.forceActiveFocus()
                }
                onMessageSelected: root.showDirectory = false
                onChatSelected: info => {
                    if (!info.member) {
                        directory.showDirectory(info.chat)
                        return
                    }
                    root.closeSearch()
                    if (info.peer) Chat.openConversationWith(info.peer,info.title)
                    else Chat.openConversation(info.chat,info.title)
                    root.showThread()
                }
            }
            Label {
                visible: root.people && !search.text
                Layout.leftMargin: 5
                text: qsTr("People and saved contacts")
                font.pixelSize: 12
                color: root.theme.textDim
            }
            component Contact: ItemDelegate {
                id: contact
                required property var model
                property bool directory: false
                objectName: directory ? "person-" + peer : "recent-" + model.conversationId
                readonly property string typing: directory ? "" : Chat.typingByRoom[String(model.conversationId)] || ""
                readonly property var queued: Chat.outbox[peer ? "p"+peer : "c"+model.conversationId]
                readonly property string spaceKind: directory ? "" : (model.spaceKind || "")
                readonly property string picture: directory ? "" : (model.picture || "")
                readonly property var peer: directory ? model.userId : model.peerUserId
                readonly property string title: Chat.contacts[String(peer)]?.name || (directory ? model.displayName : model.title) || ""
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
                width: ListView.view.width-12
                height: 70
                padding: 10
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                PressFeedback { ink: root.theme.accent; radius: 12 }
                background: Rectangle {
                    Rectangle {
                        x:1; height:36; width:4; radius:2
                        anchors.verticalCenter:parent.verticalCenter
                        visible:!contact.directory && Chat.important.includes(contact.peer ? "p"+contact.peer : "c"+contact.model.conversationId)
                        color:contact.model.unread>0 ? "#ed415d" : Qt.alpha(root.theme.textMuted,.5)
                        Behavior on color { ColorAnimation { duration:150 } }
                    }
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
                        userId:contact.peer; seed: contact.peer || contact.model.conversationId || 0
                        presence: contact.directory ? contact.model.presence : -1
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
                            Item {
                                Layout.fillWidth:true
                                implicitHeight:Math.max(contactName.implicitHeight,contactBadge.implicitHeight)
                                Label {
                                    id:contactName
                                    anchors.verticalCenter:parent.verticalCenter
                                    width:Math.min(implicitWidth,Math.max(0,parent.width-(contactBadge.visible ? contactBadge.width+5 : 0)))
                                    font.pixelSize:15; font.weight:Font.DemiBold
                                    text:contact.title; textFormat:Text.PlainText
                                    elide:Text.ElideRight
                                }
                                AccountBadge {
                                    id:contactBadge; userId:contact.peer
                                    news:!contact.directory && !contact.peer && contact.model.conversationId===Session.account.newsId
                                    anchors.left:contactName.right; anchors.leftMargin:5
                                    anchors.verticalCenter:parent.verticalCenter
                                    width:Math.min(implicitWidth,parent.width*0.6); clip:true
                                }
                            }
                            PinGrip {
                                view: recents; title: contact.title
                                objectName: "pinGrip-"+(contact.directory ? 0 : contact.model.conversationId)
                                pinIndex: contact.directory ? -1 : Chat.pins.indexOf(String(contact.model.conversationId))
                                visible: pinIndex>=0
                                count: Chat.pins.length; stride:contact.height+recents.spacing
                                onDropped:(from,to)=>Chat.movePin(contact.model.conversationId,to)
                            }
                            Label {
                                visible: !contact.directory
                                text: contact.directory || !(contact.queued?.stamp || contact.model.lastTimestamp) ? "" : Qt.formatTime(new Date(Number(contact.queued?.stamp || contact.model.lastTimestamp)), "h:mm AP")
                                color: root.theme.textDim
                                font.pixelSize: 11
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Glyph {
                                visible: !!contact.queued && !contact.typing
                                size: 14
                                name: contact.queued?.failed ? "warning" : "clock"
                                color: contact.queued?.failed ? root.theme.danger : root.theme.textMuted
                            }
                            TypingDots {
                                objectName: "typing-" + (contact.directory ? 0 : contact.model.conversationId)
                                Layout.fillWidth: true
                                visible: !!contact.typing
                                sender: contact.typing
                            }
                            EmojiPreview {
                                objectName: contact.directory ? "" : "lastMessage-" + contact.model.conversationId
                                Layout.fillWidth: true
                                visible: !contact.typing
                                catalog: Session.account.emoji || []
                                body: contact.queued ? (contact.queued.failed ? qsTr("Not sent · ") : "")+(contact.queued.body || "")
                                    : contact.directory ? (root.theme.presenceText(contact.model.presence,Chat.presenceTimes[String(contact.peer)]) || "")
                                    : (contact.model.lastText || "")
                                font.pixelSize: 13
                                color: root.theme.textMuted
                            }
                            Rectangle {
                                visible: !contact.directory && contact.model.unread > 0
                                implicitWidth: Math.max(20, badge.implicitWidth + 10)
                                implicitHeight: 20
                                radius: root.theme.radiusSm
                                color: !contact.directory && Chat.important.includes(contact.peer ? "p"+contact.peer : "c"+contact.model.conversationId) ? "#e43852" : root.theme.primary
                                Label {
                                    id: badge
                                    color: "white"
                                    anchors.centerIn: parent
                                    font.pixelSize: 11
                                    text: contact.directory ? "" : Chat.mentioned.includes(String(contact.model.conversationId)) ? "@" : contact.model.unread > 99 ? "99+" : String(contact.model.unread || 0)
                                }
                            }
                        }
                    }
                }
                onClicked: {
                    root.tabContext=0
                    if (peer)
                        Chat.openConversationWith(peer, title)
                    else
                        Chat.openConversation(model.conversationId, title)
                    root.showThread()
                }
            }
            ListView {
                MiddleScroll { view:recents }
                id:recents
                Layout.rightMargin:-12
                visible: !root.searching && !root.people && count > 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: root.folder ? Chat.folderChats(root.folder.chats) : Chat.conversations
                clip: true
                spacing: root.theme.gapXs
                delegate: Contact {}
                ScrollBar.vertical: ChatScrollBar {}
            }
            ActionButton {
                Layout.fillWidth:true
                visible:!!root.folder && !root.people && !root.searching
                text:qsTr("Manage multi-group")
                kind:"quiet"; glyph:"folder"
                onClicked:{ bundles.browse(root.folderId) }
            }
            Item { visible:!!root.folder && !root.people && !root.searching && !recents.count; Layout.fillHeight:true }
            ListView {
                MiddleScroll { view:directoryList }
                id:directoryList
                Layout.rightMargin:-12
                visible: root.people || (!root.folder && !root.searching && !root.people && recents.count === 0)
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: Chat.searchResults
                clip: true
                spacing: root.theme.gapXs
                delegate: Contact { directory: true }
                ScrollBar.vertical: ChatScrollBar {}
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
    PaneHandle {
        visible: !root.narrow && !(root.overlayShared && root.showShared)
        paneWidth: root.paneSize
        onResized: value => root.contactsWidth = Math.max(242,Math.min(485,value))
        onReset: root.contactsWidth = 0
    }
    Item {
        visible: !root.listOnly && !(root.narrow && root.showShared && Chat.canRead)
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
                Layout.margins: root.narrow ? 8 : root.theme.gapLg
                spacing: root.narrow || root.showShared ? 5 : root.theme.gap
                ActionButton {
                    visible: root.narrow
                    kind: "quiet"; glyph: "back"; hint: qsTr("Back to chats")
                    implicitHeight: 34
                    onClicked: root.showDirectory = true
                }
                Image {
                    visible: !!Chat.activeSpace.picture
                    TapHandler { onTapped:directory.showDirectory(Chat.activeSpace.id) }
                    source: Chat.activeSpace.picture || ""
                    Layout.preferredWidth: 46; Layout.preferredHeight: 46
                }
                Avatar {
                    objectName:"peerAvatar"
                    visible: !Chat.activeSpace.picture; name: Chat.activePeerName; userId:Chat.activePeerId; seed: Chat.activePeerId || Chat.activeSpace.id || 0; size: root.narrow ? 36 : 46
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: if (Chat.activePeerId) profile.open(); else if (Chat.activeSpace.id) directory.showDirectory(Chat.activeSpace.id) }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Glyph {
                            id: kindIcon
                            visible: !!Chat.activeSpace.id
                            name: Chat.activeSpace.channel ? "announce" : "people"
                            size: 17; color: root.theme.accent
                        }
                        Label {
                            Layout.maximumWidth: Math.max(42,parent.width - (kindIcon.visible ? 23 : 0) - (activeBadge.visible ? activeBadge.implicitWidth + 8 : 0))
                            text: Chat.activePeerName
                            HoverHandler { cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: if (Chat.activePeerId) profile.open(); else if (Chat.activeSpace.id) directory.showDirectory(Chat.activeSpace.id) }
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                        }
                        AccountBadge { id: activeBadge; userId: Chat.activePeerId; news:!!Chat.activeSpace.news }
                        Item { Layout.fillWidth: true }
                    }
                    Label {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        visible: !Chat.typingName
                        text: (Chat.activePeerId ? root.theme.presenceText(Chat.activePeerPresence,Chat.presenceTimes[String(Chat.activePeerId)])
                            : Chat.activeSpace.count === 1 ? (Chat.activeSpace.channel ? qsTr("Channel  ·  1 subscriber") : qsTr("Group  ·  1 member"))
                            : Chat.activeSpace.id ? (Chat.activeSpace.channel ? qsTr("Channel  ·  %1 subscribers") : qsTr("Group  ·  %1 members")).arg(Chat.activeSpace.count)
                            : qsTr("Meeting chat")) + (Chat.activeSpace.handle ? "  ·  @" + Chat.activeSpace.handle : "")
                        color: Chat.activePeerId && Chat.activePeerPresence === 1 ? root.theme.success : root.theme.textMuted
                        font.pixelSize: 13
                    }
                    TypingDots { visible: !!Chat.typingName; sender: Chat.typingName }
                }
                ActionButton {
                    visible: !!Chat.activePeerId && Chat.activePeerId !== Session.account.adminId && !root.narrow && root.people && !root.showShared
                    objectName:"sendGift"
                    glyph: "gift"; hint: qsTr("Send gift"); kind: "quiet"
                    onClicked: gifts.openFor(Chat.activePeerId, Chat.activePeerName)
                }
                ActionButton {
                    visible: !!Chat.activePeerId && Chat.activePeerId!==Session.account.adminId && !root.narrow && root.people && !root.showShared
                    objectName: "sendCredits"
                    glyph: "coin"; kind: "quiet"
                    text: root.width>1000 && !root.showShared ? qsTr("Send credits") : ""
                    hint: qsTr("Send credits")
                    enabled: !Session.accountBusy && !credits.sending
                    onClicked: credits.openForPeer()
                }
                ActionButton {
                    objectName:"startHuddle"
                    visible:!!Chat.activeSpace.id && !Chat.activeSpace.channel && Chat.canSend
                    glyph:"mic"; kind:"selected"; text:root.narrow ? "" : qsTr("Huddle")
                    hint:qsTr("Start a group audio meeting"); enabled:!Call.joining
                    onClicked:Call.createMeeting(Chat.activePeerName,false,true,Chat.activeConversationId)
                }
                ActionButton {
                    objectName: "searchInChat"
                    enabled: !!Chat.activeConversationId
                    glyph: "search"
                    kind: root.searchRoom === Chat.activeConversationId ? "selected" : "quiet"
                    hint: qsTr("Search in this chat (Ctrl+F)")
                    onClicked: root.searchWithin()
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
                    visible: !!Chat.activePeerId && Chat.activePeerId!==Session.account.adminId
                    enabled: !Call.joining
                    glyph: "phone"
                    hint: qsTr("Voice call")
                    onClicked: Call.callUser(Chat.activePeerId, Chat.activePeerName, false)
                }
                ActionButton {
                    objectName: "video"
                    visible: !!Chat.activePeerId && Chat.activePeerId!==Session.account.adminId
                    enabled: !Call.joining
                    glyph: "video"
                    kind: "primary"
                    hint: qsTr("Video call")
                    onClicked: Call.callUser(Chat.activePeerId, Chat.activePeerName, true)
                }
                ActionButton {
                    objectName: "sharedToggle"
                    glyph: "panel"
                    kind: root.showShared ? "selected" : "quiet"
                    hint: qsTr("Contact info and shared media")
                    onClicked: root.showShared = !root.showShared
                }
            }
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: root.theme.border }
            ListView {
                id:chatTabs
                objectName:"conversationTabs"; orientation:ListView.Horizontal
                visible:count>0; Layout.fillWidth:true; Layout.preferredHeight:46
                leftMargin:10; rightMargin:10; clip:true; spacing:5; boundsBehavior:Flickable.StopAtBounds
                model:root.conversationTabs
                WheelHandler {
                    onWheel:event=>chatTabs.contentX=Math.max(-10,Math.min(chatTabs.contentWidth-chatTabs.width+10,chatTabs.contentX-event.angleDelta.y/2))
                }
                delegate:ActionButton {
                    required property var modelData
                    required property int index
                    y:5; height:36; width:Math.min(implicitWidth,chatTabs.width*.75)
                    text:modelData.title; glyph:modelData.peer?"user":modelData.channel?"announce":"people"
                    readonly property bool chosen:modelData.peer ? modelData.peer===Chat.activePeerId : modelData.id===Chat.activeConversationId
                    kind:chosen?"selected":"quiet"
                    Component.onCompleted:if (chosen) chatTabs.currentIndex=index
                    onClicked:{
                        root.tabContext=modelData.parent||0
                        if (modelData.peer) Chat.openConversationWith(modelData.peer,modelData.title)
                        else Chat.openConversation(modelData.id,modelData.title)
                        root.closeSearch(); root.showThread()
                    }
                }
            }
            ChatThread { id: thread; Layout.fillWidth: true; Layout.fillHeight: true }
        }
    }
    PaneHandle {
        visible: !root.narrow && root.showShared && Chat.canRead
        reverse: true
        paneWidth: root.sideSize
        onResized: value => root.sharedWidth = Math.min(465,Math.max(235,value))
        onReset: root.sharedWidth = 0
    }
    SharedPanel {
        onSenderRequested:r=>root.openSender(r)
        visible: !root.listOnly && root.showShared && Chat.canRead
        Layout.fillWidth: root.narrow
        Layout.fillHeight: true
        Layout.preferredWidth: root.sideSize
        onCreditRequested: credits.openForPeer()
        onGiftRequested: gifts.openFor(Chat.activePeerId,Chat.activePeerName)
        onCloseRequested: root.showShared = false
    }
}
