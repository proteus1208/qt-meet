import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs
import QtMeet.Server
import QtMeet
import "components/Emoji.js" as Emoji
import "components"
import "theme"

Rectangle {
    id: root
    objectName: "adminChat"
    readonly property Theme theme: Theme {}
    property var inbox: []
    property var catalog: []
    property var peer: 0
    property var playingId:0
    onPeerChanged: playingId=0
    Component { id:mediaWindow; ImageGallery {} }
    readonly property bool news: !!peer && Admin.running && peer===Admin.newsAuthor()
    property var history: []
    property var drafts: ({})
    property var target: ({})
    property double uploading: 0
    Dialogs.FileDialog {
        id:attachment
        title:qsTr("Send a file to %1").arg(root.current?.name || "")
        onAccepted:{
            root.uploading=root.peer
            Admin.sendAttachment(root.peer,selectedFile,root.reply?.id || 0)
        }
    }
    Dialogs.FileDialog {
        id:save
        property double message:0
        property double peerId:0
        fileMode:Dialogs.FileDialog.SaveFile
        title:qsTr("Save attachment")
        onAccepted:Admin.saveAttachment(peerId,message,selectedFile)
    }
    function download(m) {
        save.peerId=peer
        save.message=m.id
        save.selectedFile=String(save.currentFolder).replace(/\/$/,"")+"/"+encodeURIComponent(m.file.replace(/[\\/:*?"<>|]/g,"_"))
        save.open()
    }
    property var editing:null
    property string savedDraft
    function editable(m) { return !!m?.mine && !m.deleted && !!m.text && !m.fileId }
    function edit(m) {
        if(!editable(m)) return
        reply=null
        if(!editing) savedDraft=composer.text
        editing=m
        composer.text=m.text
        composer.cursorPosition=composer.length
        composer.forceActiveFocus()
    }
    function cancelEdit() {
        if(!editing) return
        editing=null
        composer.text=savedDraft
        savedDraft=""
    }
    property var reply: null
    property bool searching: false
    readonly property var pinned: history.slice().reverse().find(m=>m.pinned && !m.deleted)
    readonly property var shown: {
        const q=filter.text.toLowerCase().trim()
        return !q || !searching ? history : history.filter(m=>content(m).toLowerCase().includes(q))
    }
    function content(m) {
        return m.deleted ? qsTr("Message deleted") : [m.text,m.file].filter(Boolean).join("\n")
    }
    function beginReply(m) {
        if (!m || m.deleted) return
        cancelEdit()
        reply=m
        composer.forceActiveFocus()
    }
    function jump(id) {
        searching=false
        filter.clear()
        Qt.callLater(function() {
            const index=history.findIndex(m=>m.id===id)
            if (index>=0) { list.positionViewAtIndex(index,ListView.Center); flash.idToShow=id; flash.restart() }
        })
    }
    Timer { id: flash; property double idToShow: 0; interval: 1800; onTriggered: idToShow=0 }
    function react(m,emoji) {
        Admin.directAction(peer,m.id,"react",m.mineEmoji===emoji ? "" : emoji)
    }
    function together(a,b) {
        return !!a && !!b && a.mine===b.mine && Math.abs(a.time-b.time)<300000 &&
                new Date(Number(a.time)).toDateString()===new Date(Number(b.time)).toDateString()
    }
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
    readonly property var newsSpace:Admin.spaces.find(s=>s.news)
    readonly property var current: news ? {name:qsTr("Admin news"),picture:newsSpace?.picture || ""} : Admin.onlineUsers.find(u => u.id === peer && u.approved)
    color: theme.surface
    border.color: theme.border
    radius: theme.radius
    function selectPeer(id) {
        if (!id || !Admin.running) return
        if (id===peer) { composer.forceActiveFocus(); return }
        reply=null
        filter.clear()
        searching=false
        actions.close()
        cancelEdit()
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
        if(editing) {
            Admin.directAction(peer,editing.id,"edit",Emoji.expand(composer.text,root.catalog))
            cancelEdit()
            refresh.restart()
            return
        }
        if (news ? Admin.postNews(Emoji.expand(composer.text,root.catalog)) : Admin.sendDirect(peer,Emoji.expand(composer.text,root.catalog),reply?.id || 0)) {
            reply=null
            composer.clear()
            searching=false
            filter.clear()
            delete drafts[peer]
            Admin.loadThread(peer)
            Admin.loadInbox()
            composer.forceActiveFocus()
        }
    }
    onActiveChanged: if (active) {
        if (!newsSpace) Admin.spaceAction("LIST")
        Admin.loadInbox()
        if (peer) Admin.loadThread(peer)
    }
    readonly property int unread:inbox.reduce((sum,row)=>sum+Number(row.unread||0),0)
    Timer { id:inboxRefresh; interval:160; onTriggered:if(Admin.running) Admin.loadInbox() }
    Timer { running: Admin.running; repeat:true; interval:root.active ? 1800 : 15000; onTriggered:Admin.loadInbox() }
    Connections {
        target: Admin
        function onAttachmentFinished(id,sent) {
            root.uploading=0
            if (!sent) return
            Admin.loadInbox()
            if (id===root.peer) {
                root.reply=null
                Admin.loadThread(id)
            }
        }
        function onDirectChanged(room) {
            if (!inboxRefresh.running) inboxRefresh.start()
            if (root.active && root.history.length && room===root.history[0].room) refresh.restart()
        }
        function onRunningChanged() {
            if (Admin.running) inboxRefresh.restart()
            if (!Admin.running) {
                root.uploading=0
                root.peer = 0
                root.reply=null
                actions.close()
                root.cancelEdit()
                root.drafts = ({})
                root.inbox = []
                root.history = []
                composer.clear()
                search.clear()
            }
        }
        function onInboxReady(rows) {
            if (!Admin.running || JSON.stringify(rows) === JSON.stringify(root.inbox)) return
            const previous = root.inbox.find(r => r.peer === root.peer)
            const latest = rows.find(r => r.peer === root.peer)
            root.inbox = rows
            if (root.active && root.peer && !root.loading && (latest?.lastId !== previous?.lastId || latest?.preview !== previous?.preview))
                Admin.loadThread(root.peer)
        }
        function onThreadReady(id,before,rows) {
            if (id !== root.peer) return
            root.loading = false
            const y=list.contentY-list.originY
            const offset = list.contentHeight - y
            const bottom=list.atYEnd || !root.history.length
            const samePage=!before && rows.length && root.history.length &&
                rows.some(m=>m.id===root.history[root.history.length-1].id)
            const keep=samePage ? root.history.filter(m=>m.id<rows[0].id) : []
            if (!keep.length) root.older=rows.length===60
            root.history=before ? rows.concat(root.history) : keep.concat(rows)
            Qt.callLater(function() {
                list.forceLayout()
                if (bottom && !before) list.positionViewAtEnd()
                else list.contentY=list.originY+Math.max(-list.topMargin,before ? list.contentHeight-offset : y)
            })
        }
    }
    Timer {
        id: refresh
        interval: 90
        onTriggered: {
            if (!root.active || !root.peer) return
            if (root.loading) restart()
            else Admin.loadThread(root.peer)
        }
    }
    AppMenu {
        id: actions
        Row {
            visible:!root.news
            height: visible ? 42 : 0
            spacing: 1
            Repeater {
                model: ["❤️","👍","😂","🔥","😮","👏"]
                delegate: AbstractButton {
                    required property string modelData
                    width: 36; height: 40
                    background: Rectangle { radius: 18; color: root.target.mineEmoji===parent.modelData ? root.theme.accentSoft : "transparent" }
                    contentItem: Image {
                        sourceSize: Qt.size(36, 36)
                        source: Emoji.symbols.get(parent.modelData) || ""
                        fillMode: Image.PreserveAspectFit
                        scale: parent.hovered ? 0.95 : 0.69
                        Behavior on scale { NumberAnimation { duration: 115 } }
                    }
                    onClicked: { actions.close(); root.react(root.target,modelData) }
                }
            }
        }
        AppMenuItem { visible:root.editable(root.target); glyph:"edit"; text:qsTr("Edit"); onTriggered:root.edit(root.target) }
        AppMenuItem { visible:!root.news; glyph:"reply"; text:qsTr("Reply"); onTriggered:root.beginReply(root.target) }
        AppMenuItem { glyph:"copy"; text:qsTr("Copy text"); onTriggered:Shell.copyText(Emoji.portable(root.content(root.target))) }
        AppMenuItem {
            visible:!root.news; glyph:"pin"; text:root.target.pinned ? qsTr("Unpin") : qsTr("Pin")
            onTriggered:Admin.directAction(root.peer,root.target.id,root.target.pinned ? "unpin" : "pin")
        }
        AppMenuItem {
            visible:!root.news && !!root.target.mine; glyph:"trash"; text:qsTr("Delete"); destructive:true
            onTriggered:Admin.directAction(root.peer,root.target.id,"delete")
        }
    }
    RowLayout {
        anchors.fill: parent
        anchors.margins: 1
        spacing: 0
        ColumnLayout {
            Layout.preferredWidth: Math.min(308,root.width * 0.34)
            Layout.maximumWidth: Layout.preferredWidth
            Layout.fillHeight: true
            Layout.margins: 10
            spacing: 9
            Field {
                id: search
                enabled: Admin.running
                glyph: "search"
                placeholderText: qsTr("Search people")
                Layout.fillWidth: true
            }
            Rectangle {
                objectName: "adminNews"
                Layout.fillWidth:true; implicitHeight:66; radius:root.theme.radiusSm
                color: root.news ? root.theme.accentSoft : hover.hovered ? root.theme.surfaceHover : "transparent"
                HoverHandler { id:hover }
                TapHandler { onTapped:root.selectPeer(Admin.newsAuthor()) }
                RowLayout {
                    anchors.fill:parent; anchors.margins:9; spacing:9
                    Avatar { size:42; name:qsTr("Admin news"); picture:root.newsSpace?.picture || "" }
                    ColumnLayout {
                        Layout.fillWidth:true; spacing:3
                        RowLayout {
                            Glyph { name:"announce"; size:16; color:root.theme.accent }
                            Label { Layout.fillWidth:true; elide:Text.ElideRight; text:qsTr("Admin news"); font.bold:true; color:root.theme.text }
                        }
                        RowLayout {
                            spacing:4
                            Glyph { name:"pin"; size:13; color:root.theme.textMuted }
                            Label { Layout.fillWidth:true; elide:Text.ElideRight; text:qsTr("All members"); color:root.theme.textMuted; font.pixelSize:12 }
                        }
                    }
                }
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2
                Layout.rightMargin:-9
                model: root.recipients
                reuseItems: true
                ScrollBar.vertical: ChatScrollBar {}
                delegate: ItemDelegate {
                    id: contact
                    required property var modelData
                    readonly property var person: modelData.user
                    readonly property var chat: modelData.chat
                    width: ListView.view.width-9
                    height: 66
                    padding: 9
                    onClicked: root.selectPeer(person.id)
                    background: Rectangle {
                        radius: root.theme.radiusSm
                        color: root.peer===contact.person.id ? root.theme.accentSoft
                             : contact.hovered ? root.theme.surfaceHover : "transparent"
                    }
                    contentItem: RowLayout {
                        spacing: 10
                        UserAvatar { size:42; person:contact.person; presence:contact.person.online ? 1 : 0 }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            RowLayout {
                                spacing: 5
                                Label {
                                    Layout.maximumWidth: Math.max(40,contact.width-88-(contact.chat ? 40 : 0)-(roles.visible ? roles.implicitWidth : 0))
                                    elide: Text.ElideRight; textFormat: Text.PlainText
                                    text: contact.person.name+(contact.person.premium?"  ⭐":""); font.weight: Font.DemiBold; color: root.theme.text
                                }
                                RoleTag { id:roles; value:contact.person.roleName || ""; Layout.maximumWidth:Math.min(92,contact.width*0.26) }
                                Item { Layout.fillWidth:true }
                            }
                            EmojiPreview {
                                Layout.fillWidth:true
                                catalog:root.catalog
                                body:contact.chat?.preview || "@"+contact.person.username
                                font.pixelSize:12; color:root.theme.textMuted
                            }
                        }
                        ColumnLayout {
                            visible: !!contact.chat
                            spacing:4
                            Label {
                                font.pixelSize:11; color:root.theme.textDim
                                text: {
                                    if (!contact.chat) return ""
                                    const date=new Date(Number(contact.chat.time))
                                    return date.toDateString()===new Date().toDateString() ? Qt.formatTime(date,"hh:mm") : Qt.formatDate(date,"MMM d")
                                }
                            }
                            Rectangle {
                                Layout.alignment: Qt.AlignRight
                                visible: root.peer!==contact.person.id && !!contact.chat?.unread
                                implicitWidth: Math.max(20,badge.width+10); implicitHeight:20; radius:10; color:root.theme.primary
                                Label { id:badge; anchors.centerIn:parent; color:"white"; font.pixelSize:12; text:contact.chat?.unread || "" }
                            }
                        }
                    }
                }
                Label { visible:!parent.count; anchors.centerIn:parent; text:qsTr("No users found"); color:root.theme.textMuted }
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
                    Layout.fillWidth:true
                    Layout.leftMargin:16; Layout.rightMargin:12
                    Layout.preferredHeight:68
                    spacing:11
                    UserAvatar { visible:!root.news; size:44; person:root.current }
                    Avatar { visible:root.news; size:44; name:qsTr("Admin news"); picture:root.newsSpace?.picture || "" }
                    ColumnLayout {
                        Layout.fillWidth:true
                        spacing:3
                        RowLayout {
                            spacing:6
                            Label {
                                Layout.maximumWidth:Math.max(45,list.width-170-(tag.visible ? tag.implicitWidth : 0))
                                elide:Text.ElideRight; textFormat:Text.PlainText
                                text:(root.current?.name || "")+(root.current?.premium?"  ⭐":""); color:root.theme.text; font.pixelSize:16; font.weight:Font.DemiBold
                            }
                            RoleTag { id:tag; value:root.current?.roleName || "" }
                            Item { Layout.fillWidth:true }
                        }
                        Label {
                            Layout.fillWidth:true; elide:Text.ElideRight; textFormat:Text.PlainText
                            text:root.news ? qsTr("Channel · Visible to all members") : (root.current?.online ? qsTr("Online") : qsTr("Offline"))+"  ·  @"+(root.current?.username || "")
                            font.pixelSize:12; color:root.current?.online ? root.theme.accent : root.theme.textMuted
                        }
                    }
                    ActionButton {
                        glyph:root.searching ? "close" : "search"; kind:root.searching ? "selected" : "quiet"
                        hint:qsTr("Search this conversation")
                        onClicked:{
                            root.searching=!root.searching
                            if (root.searching) filter.forceActiveFocus()
                            else { filter.clear(); composer.forceActiveFocus() }
                        }
                    }
                }
                Field {
                    id:filter
                    Layout.fillWidth:true; Layout.leftMargin:12; Layout.rightMargin:12; Layout.bottomMargin:8
                    visible:root.searching
                    glyph:"search"; placeholderText:qsTr("Search loaded messages")
                    Keys.onEscapePressed:{ root.searching=false; clear(); composer.forceActiveFocus() }
                }
                RowLayout {
                    visible:!!root.pinned && !root.searching
                    Layout.fillWidth:true; Layout.leftMargin:16; Layout.rightMargin:10; Layout.bottomMargin:8
                    Rectangle { implicitWidth:3; implicitHeight:34; radius:1; color:root.theme.accent }
                    ColumnLayout {
                        Layout.fillWidth:true; spacing:1
                        Label { text:qsTr("Pinned message"); font.weight:Font.DemiBold; font.pixelSize:12; color:root.theme.accent }
                        Label {
                            Layout.fillWidth:true; text:root.pinned ? root.content(root.pinned) : ""
                            maximumLineCount:1; elide:Text.ElideRight; textFormat:Text.PlainText; color:root.theme.text
                        }
                        TapHandler { onTapped:root.jump(root.pinned.id) }
                    }
                    ActionButton {
                        glyph:"close"; hint:qsTr("Unpin"); kind:"quiet"; implicitHeight:32
                        onClicked:Admin.directAction(root.peer,root.pinned.id,"unpin")
                    }
                }
                Rectangle { Layout.fillWidth:true; implicitHeight:1; color:root.theme.border }
                Rectangle {
                    Layout.fillWidth:true; Layout.fillHeight:true; color:root.theme.chatBg
                    Image { anchors.fill:parent; fillMode:Image.Tile; source:"theme/ChatPattern.svg"; opacity:root.theme.dark ? 0.18 : 0.24 }
                    ListView {
                        id:list
                        MiddleScroll { view:list }
                        objectName:"adminMessages"
                        anchors.fill:parent
                        clip:true; reuseItems:true
                        boundsBehavior:Flickable.StopAtBounds
                        Binding on topMargin { delayed:true; value:Math.max(9,list.height-list.contentHeight-list.bottomMargin) }
                        bottomMargin:12
                        model:root.shown
                        ScrollBar.vertical:ChatScrollBar {}
                        onContentYChanged: if (!prefetch.running) prefetch.start()
                        Timer {
                            id:prefetch
                            interval:24
                            onTriggered:{
                                if (!list.visible || !root.older || root.loading || root.searching ||
                                    !root.history.length || list.contentY-list.originY>list.height*1.5) return
                                root.loading=true
                                Admin.loadThread(root.peer,root.history[0].id)
                            }
                        }
                        delegate:Item {
                            id:msg
                            required property int index
                            required property var modelData
                            readonly property bool mine:!!modelData.mine
                            readonly property bool visual:mediaItem.visual && !!modelData.file
                            readonly property bool overlayTime:visual && !body.visible && !reactions.visible
                            readonly property var previous:root.shown[index-1]
                            readonly property bool first:!root.together(previous,modelData)
                            readonly property bool last:!root.together(modelData,root.shown[index+1])
                            readonly property date sent:new Date(Number(modelData.time))
                            readonly property bool day:!previous || new Date(Number(previous.time)).toDateString()!==sent.toDateString()
                            width:list.width
                            height:bubble.height+(day ? 43 : first ? 9 : 2)
                            Rectangle {
                                anchors.fill:parent
                                color:root.theme.accentSoft; opacity:flash.idToShow===msg.modelData.id ? 1 : 0
                                Behavior on opacity { NumberAnimation { duration:210 } }
                            }
                            Label {
                                visible:msg.day
                                y:8; anchors.horizontalCenter:parent.horizontalCenter
                                text:Qt.formatDate(msg.sent,msg.sent.getFullYear()===new Date().getFullYear() ? "MMMM d" : "MMMM d, yyyy")
                                color:root.theme.text; font.weight:Font.DemiBold; font.pixelSize:12
                                leftPadding:13; rightPadding:13; topPadding:4; bottomPadding:4
                                background:Rectangle { color:root.theme.surfaceHover; radius:15 }
                            }
                            MessageBubble {
                                id:bubble
                                anchors.bottom:parent.bottom
                                x:msg.mine ? msg.width-width-21 : 21
                                width:Math.min(msg.width*0.79,Math.max(msg.modelData.file ? 300 : body.singleEmoji ? 92 : stamp.width+24,body.implicitWidth+stamp.width+30,
                                    quote.visible ? 215 : 0,reactions.visible ? reactions.implicitWidth+stamp.width+31 : 0))
                                height:msg.visual ? inside.implicitHeight : Math.max(34,inside.implicitHeight+12)
                                theme:root.theme; outgoing:msg.mine; first:msg.first; last:msg.last
                                visual:msg.visual; singleEmoji:body.singleEmoji
                                Column {
                                    id:inside
                                    x:msg.visual ? 0 : 10; y:msg.visual ? 0 : 6; width:parent.width-2*x; spacing:msg.visual ? 0 : 3
                                    Label {
                                        id:quote
                                        visible:!!msg.modelData.replyId
                                        width:parent.width
                                        text:msg.modelData.reply || qsTr("Message unavailable")
                                        padding:6; font.pixelSize:12; color:root.theme.text
                                        maximumLineCount:1; elide:Text.ElideRight; textFormat:Text.PlainText
                                        background:Rectangle { radius:6; color:root.theme.accentSoft; Rectangle { width:3; height:parent.height; color:root.theme.accent } }
                                        TapHandler { onTapped:root.jump(msg.modelData.replyId) }
                                    }
                                    MessageAttachment {
                                        id:mediaItem
                                        width:parent.width; visible:!!msg.modelData.file
                                        mediaChat:null
                                        fileId:msg.modelData.fileId || ""
                                        fileName:msg.modelData.file || ""
                                        mime:msg.modelData.mime || ""
                                        size:msg.modelData.fileSize || 0
                                        localUrl:msg.modelData.mediaUrl || ""
                                        selected:root.playingId===msg.modelData.id
                                        inView:root.visible && !!root.Window.window?.visible && root.Window.window.visibility!==Window.Minimized && msg.y+msg.height>list.contentY && msg.y<list.contentY+list.height
                                        onPlay:root.playingId=msg.modelData.id
                                        onStop:root.playingId=0
                                        onDownload:root.download(msg.modelData)
                                        onOpen:movie=>{
                                            if (localUrl.toString()) mediaWindow.createObject(root,{playlist:[{name:fileName,url:localUrl}],playlistIndex:0,video:movie,visible:true})
                                        }
                                    }
                                    MessageText {
                                        id:body
                                        theme:root.theme; catalog:root.catalog
                                        visible:!!raw
                                        deleted:!!msg.modelData.deleted
                                        raw:deleted ? qsTr("Message deleted") : msg.modelData.text || ""
                                        onMention:handle=>{
                                            const user=Admin.onlineUsers.find(u=>u.approved && u.username.toLowerCase()===handle.toLowerCase())
                                            if (user) root.selectPeer(user.id)
                                        }
                                    }
                                    Row {
                                        id:reactions
                                        visible:!!msg.modelData.mineEmoji || !!msg.modelData.peerEmoji
                                        spacing:4
                                        Repeater {
                                            model:Array.from(new Set([msg.modelData.mineEmoji,msg.modelData.peerEmoji].filter(Boolean)))
                                            delegate:Rectangle {
                                                required property string modelData
                                                height:23; width:both ? 44 : 31; radius:12
                                                readonly property bool both:msg.modelData.mineEmoji===msg.modelData.peerEmoji
                                                color:msg.modelData.mineEmoji===modelData ? root.theme.primary : root.theme.accentSoft
                                                Row {
                                                    anchors.centerIn:parent; height:parent.height; spacing:3
                                                    Image {
                                                        anchors.verticalCenter:parent.verticalCenter
                                                        width:17; height:17; sourceSize:Qt.size(width,height)
                                                        source:Emoji.symbols.get(parent.parent.modelData) || ""
                                                    }
                                                    Label {
                                                        visible:parent.parent.both; text:"2"; font.pixelSize:12; color:"white"
                                                        height:parent.height; verticalAlignment:Text.AlignVCenter
                                                    }
                                                }
                                                TapHandler { onTapped:root.react(msg.modelData,parent.modelData) }
                                            }
                                        }
                                    }
                                    Item {
                                        width:1
                                        height:!msg.overlayTime && !reactions.visible && (!body.visible || body.singleEmoji || body.lastRight+stamp.width+8>body.width) ? stamp.height : 0
                                    }
                                }
                                Rectangle { visible:msg.overlayTime; anchors.fill:stamp; anchors.margins:-4; radius:9; color:"#a4091626" }
                                Row {
                                    id:stamp
                                    anchors.right:parent.right; anchors.rightMargin:8
                                    anchors.bottom:parent.bottom; anchors.bottomMargin:msg.overlayTime ? (mediaItem.video ? 48 : 10) : 6
                                    spacing:4
                                    Label {
                                        text:(msg.modelData.edited && !msg.modelData.deleted ? qsTr("edited ") : "")+Qt.formatTime(msg.sent,"h:mm AP")
                                        color:msg.overlayTime ? "white" : root.theme.textMuted; font.pixelSize:13
                                    }
                                    Glyph {
                                        visible:msg.mine && !msg.modelData.deleted && !root.news
                                        name:msg.modelData.seen ? "receipt" : "sent"; size:16
                                        color:root.theme.dark ? "#75caff" : "#298858"
                                    }
                                }
                                TapHandler {
                                    enabled:!msg.modelData.deleted; acceptedButtons:Qt.RightButton
                                    onTapped:point=>{
                                        root.target=msg.modelData
                                        actions.popup(bubble,point.position.x,point.position.y)
                                    }
                                }
                            }
                        }
                        Label {
                            anchors.centerIn:parent; visible:!list.count && !root.loading
                            text:filter.text ? qsTr("No matches") : root.news ? qsTr("Post your first announcement to all members.") : qsTr("Only this user will receive your message.")
                            color:root.theme.textDim
                        }
                    }
                }
                RowLayout {
                    visible:!!root.reply || !!root.editing
                    Layout.leftMargin:14; Layout.rightMargin:12; Layout.topMargin:8
                    Glyph { name:root.editing ? "edit":"reply"; color:root.theme.accent; size:19 }
                    Label {
                        Layout.fillWidth:true
                        text:root.editing ? qsTr("Editing message") : root.reply ? root.content(root.reply) : ""; textFormat:Text.PlainText
                        elide:Text.ElideRight; maximumLineCount:1; color:root.theme.text
                    }
                    ActionButton { glyph:"close"; hint:qsTr("Cancel"); kind:"quiet"; implicitHeight:32; onClicked:{root.cancelEdit();root.reply=null} }
                }
                Rectangle {
                    Layout.fillWidth:true; Layout.margins:9
                    implicitHeight:Math.max(50,scroll.implicitHeight+10)
                    radius:16; color:root.theme.bg; border.color:root.theme.border
                    Completions {
                        id:complete; editor:composer; allowPeople:false; catalog:root.catalog
                        width:parent.width; y:-height-7
                    }
                    RowLayout {
                        anchors.fill:parent; anchors.margins:5; spacing:5
                        ActionButton {
                            visible:!root.uploading && !root.news
                            glyph:"clip"; kind:"quiet"; hint:qsTr("Send a file"); implicitHeight:38
                            onClicked:attachment.open()
                        }
                        BusyIndicator { visible:!!root.uploading; running:visible; implicitWidth:38; implicitHeight:38 }
                        ScrollView {
                            ScrollBar.vertical: ChatScrollBar {}
                            id:scroll
                            Layout.fillWidth:true; Layout.leftMargin:8
                            implicitHeight:Math.min(114,composer.implicitHeight)
                            clip:true
                            ScrollBar.horizontal.policy:ScrollBar.AlwaysOff
                            TextArea {
                                id:composer
                                ContextMenu.menu: EditMenu { editor:composer; copyAction:text=>Shell.copyText(Emoji.portable(text)) }
                                objectName:"directComposer"
                                placeholderText:root.news ? qsTr("Post to all members…") : qsTr("Write a message as Admin…")
                                wrapMode:TextEdit.Wrap; textFormat:TextEdit.PlainText
                                placeholderTextColor:root.theme.textMuted; color:root.theme.text
                                font.pixelSize:14; background:null
                                onCursorPositionChanged:if (complete) complete.update()
                                onTextChanged:if (complete) complete.update()
                                onActiveFocusChanged:if (complete) complete.update()
                                Keys.onPressed:event=>{
                                    if (Emoji.copySelection(event,composer,Shell) || complete.key(event) || Emoji.pasteCodes(event,composer,Shell,root.catalog)) return
                                    if(!inputMethodComposing && event.key===Qt.Key_Up && !event.modifiers && !length && !root.reply && !root.editing) {
                                        root.edit(root.history.slice().reverse().find(m=>root.editable(m)))
                                        event.accepted=!!root.editing
                                        return
                                    }
                                    if(event.key===Qt.Key_Escape && root.editing) {event.accepted=true; root.cancelEdit(); return}
                                    if (!inputMethodComposing && (event.key===Qt.Key_Enter || event.key===Qt.Key_Return) && !(event.modifiers & Qt.ShiftModifier)) {
                                        event.accepted=true
                                        root.submit()
                                    }
                                }
                            }
                        }
                        Label { visible:composer.length>8192; text:composer.length+"/8192"; color:root.theme.danger }
                        ActionButton {
                            glyph:"emoji"; kind:"quiet"; hint:qsTr("Emoji"); implicitHeight:38
                            onClicked:{ picker.start=composer.selectionStart; picker.end=composer.selectionEnd; picker.open() }
                            EmojiPicker {
                                id:picker
                                custom:root.catalog
                                property int start
                                property int end
                                x:parent.width-width+45; y:-height-14
                                onPicked:symbol=>{
                                    composer.remove(start,end)
                                    composer.insert(start,symbol)
                                    composer.cursorPosition=start+symbol.length
                                    composer.forceActiveFocus()
                                }
                            }
                        }
                        ActionButton {
                            glyph:root.editing ? "check":"send"; kind:"primary"; hint:root.editing ? qsTr("Save edit") : root.news ? qsTr("Post news") : qsTr("Send privately"); implicitHeight:38
                            enabled:!!composer.text.trim() && composer.length<=8192 && !!root.current
                            onClicked:root.submit()
                        }
                    }
                }
            }
        }
    }
}
