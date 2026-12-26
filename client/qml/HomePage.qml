import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import QtMultimedia
import QtQuick.Dialogs as FileDialogs
import "theme"
import "components"
import "components/Emoji.js" as Emoji

Page {
    id: page
    objectName: "home"
    readonly property Theme theme: Theme {}
    property int currentNav: Session.account.notices?.length ? 7 : 0
    property real menuSize: 0
    readonly property real railWidth: width<740 ? 76 : Math.min(width-580,menuSize || (width<1100 ? 76 : 184))
    readonly property bool compact: railWidth < 150
    readonly property var sections: [qsTr("Chats"), qsTr("People"), qsTr("Meetings"),
                                     qsTr("Files"), qsTr("Live channels"), qsTr("Transfers"),qsTr("Wallet"),qsTr("Home")]
    readonly property var icons: ["chat", "people", "video", "folder", "live", "transfer","gift","home"]
    background: Rectangle { color: page.theme.bg }
    readonly property bool chatFocused: !Session.locked && visible && currentNav < 2 && !!Window.window &&
        Window.window.active && Window.window.visible && Window.window.visibility !== Window.Minimized
    onChatFocusedChanged: Session.setChatFocused(page,chatFocused)
    Component.onCompleted: {
        Session.setChatFocused(page,chatFocused)
        Chat.searchUsers("")
    }
    MediaPlayer {
        id: messageSound; objectName: "messageSound"
        audioOutput: AudioOutput {}
        source: "qrc:/sounds/msg_incoming.wav"
    }

    function showNotice(id) {
        navigate(7)
        board.select(id)
    }
    function navigate(index) {
        currentNav = index
        if (index===7) board.selectedId=""
        if (index < 2 && chats.narrow) chats.showDirectory = true
        if (index === 1)
            chats.findPeople()
        if (index === 3)
            Explorer.refresh()
        if (index === 4)
            Call.refreshChannels()
    }
    function notify(message, error = false, isMessage = false) {
        notice.isMessage = isMessage
        notice.text = message
        notice.color = error ? theme.danger : theme.text
        hideNotice.restart()
    }
    property var pendingChat:null
    Connections {
        target:Session
        function onSessionChanged() { if (!Session.loggedIn) page.pendingChat=null }
        function onLockChanged() {
            if (!Session.locked && Session.loggedIn && page.pendingChat) {
                const c=page.pendingChat
                page.pendingChat=null
                // Consume the locked notification before the next navigation.
                // A deferred callback could take focus back from Files.
                cards.openChat(c.room,c.peer,c.title)
            }
        }
    }
    NotificationStack {
        id: cards
        host: page.Window.window
        onOpenChat: (room, peer, title) => {
            if (Session.locked) { page.pendingChat={room:room,peer:peer,title:title}; Shell.showWindow(); return }
            for (const win of page.windows) {
                if (room && win?.kind==="MeetingView" && win.conversation?.activeConversationId===room) {
                    win.openMeetingChat()
                    return
                }
            }
            Shell.showWindow()
            if (!room && !peer) return
            page.navigate(0)
            if (peer) Chat.openConversationWith(peer,title)
            else Chat.openConversation(room,title)
            chats.showThread()
        }
    }
    Component { id: floating; SessionWindow {} }
    property var windows: []
    function launch(values) {
        const win = floating.createObject(page,values)
        if (!win) return
        windows = windows.concat([win])
        const temporaryRoom=win.kind==="MeetingView" ? win.sessionCall.meetingConversationId : 0
        win.closing.connect(() => {
            if (temporaryRoom) {
                for (const card of cards.cards.slice()) if (card.room===temporaryRoom) card.dismiss(true)
            }
            page.windows = page.windows.filter(w => w && w !== win)
        })
    }
    Connections {
        target: Call
        function onWindowRequested(controller) {
            if (!Session.loggedIn) return
            for (const win of page.windows) {
                if (win && win.sessionCall === controller) { win.bringForward(); return }
            }
            const source = controller.state === 4 ? "MeetingView"
                         : controller.state === 5 ? "ChannelWatchView" : "CallView"
            page.launch({kind: source, sessionCall: controller})
        }
        function onCallEnded(reason) {
            if (reason === "declined")
                page.notify(qsTr("Call declined."))
            if (reason === "peer_left")
                page.notify(qsTr("The other person disconnected."))
        }
        function onErrorOccurred(message) { page.notify(message, true) }
    }
    Connections {
        target: Chat
        function onErrorOccurred(reason) { page.notify(reason, true) }
        function onMessageArrived() {
            if (Shell.notificationsEnabled) {
                messageSound.stop()
                messageSound.play()
            }
        }
        function onIncomingMessage(fromName, text, room, peer, title) {
            cards.push(fromName,text,room,peer,title)
        }
        function onDownloaded(path) { page.notify(qsTr("Saved to %1").arg(path)) }
    }
    Connections {
        target: Explorer
        function onPlayRequested(name) {
            hideNotice.stop()
            page.launch({kind: "PlayerPage", mediaName: name, sourceUrl: Explorer.mediaUrl, playlist: Explorer.folderMedia(Explorer.mediaUrl,false)})
        }
        function onImageRequested(url,name) {
            page.launch({kind: "ImageView", mediaName: name, sourceUrl: url, playlist:Explorer.folderMedia(url,true)})
        }
        function onDownloadStarted(name) { page.notify(qsTr("Downloading %1").arg(name)) }
        function onErrorOccurred(message) { page.notify(message, true) }
    }
    Connections {
        target: Session
        function onStorageError(message) { page.notify(message, true) }
    }
    Connections {
        target: Shell
        function onShowHotkeyFailed(message) { page.notify(message, true) }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: page.railWidth
            color: page.theme.rail
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 15
                spacing: 6
                Brand {
                    Layout.leftMargin: page.compact ? 7 : 10
                    Layout.topMargin: 12
                    visible: Qt.platform.os !== "windows"
                    Layout.bottomMargin: 15
                    compact: page.compact
                }
                Repeater {
                    // Contacts are a tab within Chats. Keep the existing page IDs
                    // for links from notifications and other windows.
                    model: [7,0,2,3,4,5,6]
                    ActionButton {
                        id: navButton
                        required property int modelData
                        objectName: "nav" + modelData
                        Layout.fillWidth: true
                        Layout.preferredHeight: page.height < 660 ? 37 : 43
                        alignLeft: !page.compact
                        kind: (page.currentNav === modelData || (modelData === 0 && page.currentNav === 1)) ? "selected" : "quiet"
                        glyph: page.icons[modelData]
                        iconSize: 21
                        text: page.compact ? "" : page.sections[modelData]
                        hint: page.compact ? page.sections[modelData] : ""
                        onClicked: page.navigate(modelData)
                        Rectangle {
                            objectName: navButton.modelData===0 ? "chatsUnread" : ""
                            readonly property int total: navButton.modelData===0 ? Chat.conversations.totalUnread : 0
                            visible: total>0
                            anchors.right: parent.right; anchors.rightMargin: page.compact ? 0 : 10
                            y: page.compact ? 0 : (parent.height-height)/2
                            width: Math.max(height,unreadText.implicitWidth+10)
                            height: page.compact ? 17 : 20
                            radius: height/2
                            color: "#397bd7"
                            Label {
                                id: unreadText; anchors.centerIn: parent; color: "white"
                                font.pixelSize: 11; font.weight: Font.DemiBold
                                text: parent.total>99 ? "99+" : parent.total
                            }
                        }
                    }
                }
                Item { Layout.fillHeight: true }
                ActionButton {
                    Layout.fillWidth: true
                    alignLeft: !page.compact
                    kind: "quiet"
                    text: page.compact ? "" : qsTr("Settings")
                    hint: page.compact ? qsTr("Settings") : ""
                    glyph: "settings"
                    objectName: "openSettings"
                    onClicked: settings.open()
                }
                ActionButton {
                    objectName: "signOut"
                    Layout.fillWidth: true
                    alignLeft: !page.compact
                    kind: "quiet"
                    text: page.compact ? "" : qsTr("Sign out")
                    hint: page.compact ? qsTr("Sign out") : ""
                    glyph: "exit"
                    onClicked: Session.logout()
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    Layout.topMargin: 10
                    Layout.bottomMargin: 10
                    color: page.theme.border
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.margins: 6
                    spacing: page.theme.gap
                    Avatar { name: Session.displayName; userId:Session.userId; seed: Session.userId; presence: page.chatFocused ? 1 : 0 }
                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: !page.compact
                        spacing: 2
                        Item {
                            Layout.fillWidth:true
                            implicitHeight:Math.max(18,myName.implicitHeight)
                            readonly property string badge:Session.account.badges?.[String(Session.userId)]?.badge || ""
                            Label {
                                id:myName
                                width:Math.min(implicitWidth,Math.max(0,parent.width-(mySymbol.visible ? 22 : 0)))
                                anchors.verticalCenter:parent.verticalCenter
                                text:Session.displayName; textFormat:Text.PlainText
                                font.weight:Font.DemiBold; elide:Text.ElideRight
                            }
                            Item {
                                id:mySymbol; width:18; height:18
                                visible:!!Session.account.premium || !!parent.badge
                                anchors.left:myName.right; anchors.leftMargin:4; anchors.verticalCenter:parent.verticalCenter
                                Image {
                                    id:myEmoji; anchors.fill:parent
                                    sourceSize: Qt.size(18, 18)
                                    source:Emoji.source(parent.parent.badge,Session.account.emoji)
                                }
                                Label { visible:!myEmoji.source.toString(); anchors.centerIn:parent; text:"✦"; color:page.theme.accent }
                            }
                        }
                        RowLayout {
                            spacing: 4
                            Coin { size: 15 }
                            Label {
                                Layout.fillWidth: true
                                text: String(Session.account.credits || 0)
                                color: page.theme.textMuted
                                elide: Text.ElideRight; font.pixelSize: 12; font.weight: Font.DemiBold
                            }
                        }
                    }
                }
            }
        }
        PaneHandle {
            paneWidth: page.railWidth
            onResized: value => page.menuSize = Math.min(278,Math.max(76,value))
            onReset: page.menuSize = 0
        }
        Flickable {
            id: workspace
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: page.currentNav < 2 ? width : Math.max(770,width)
            contentHeight: height
            ScrollBar.horizontal: ScrollBar {}
            StackLayout {
            width: workspace.contentWidth
            height: workspace.height
            currentIndex: Math.max(0, page.currentNav - 1)
            ChatPage {
                id: chats
                people: page.currentNav === 1
                onChatsRequested: page.navigate(0)
                onPeopleRequested: page.navigate(1)
                onMeetingRequested: page.navigate(2)
            }
            MeetingsPage {}
            ExplorerPage {}
            ChannelsPage {}
            TransfersPage { onChatsRequested:page.navigate(0); onFilesRequested:page.navigate(3) }
            Item { WalletPage {
                anchors.fill: parent; anchors.margins: 20
                onSenderRequested:r=>chats.openSender(r)
                onAdminRequested: { page.navigate(0); Chat.openConversationWith(Session.account.adminId,"Admin"); chats.showThread() }
            } }
            Item {
                NoticeBoard {
                    id: board
                    anchors.fill:parent; anchors.margins:20
                    provider:Session; notices:Session.account.notices || []
                    onGallery: (items,index) => page.launch({kind:"ImageView",mediaName:items[index].name,sourceUrl:items[index].url,playlist:items})
                    onDownload: entry => Chat.downloadNotice(entry.asset,entry.name)
                }
            }
            }
        }
    }

    FileDialogs.FileDialog {
        id: avatarPicker
        nameFilters: [qsTr("Pictures (*.jpg *.jpeg *.png *.webp *.bmp)")]
        onAccepted:crop.begin(selectedFile)
    }
    FramePicker { id:framePicker }
    AvatarCrop {
        id:crop
        onSave:(url,scale,x,y)=>settings.uploadAvatar(url,scale,x,y)
    }
    AppDialog {
        id: settings
        objectName: "settingsDialog"
        property bool updatingPhoto:false
        property string photoError
        function uploadAvatar(file,zoom,x,y) {
            if(Session.accountBusy) { photoError=qsTr("Account is updating. Try again in a moment."); return }
            photoError=""
            updatingPhoto=true
            Session.accountAction({op:"AVATAR",source:file,zoom:zoom||1,x:x??0.5,y:y??0.5})
        }
        Connections {
            target:Session
            function onAccountResult(message,failed) {
                if(!settings.updatingPhoto) return
                settings.updatingPhoto=false
                settings.photoError=failed ? message : ""
            }
        }
        modal: true
        anchors.centerIn: parent
        width: Math.min(456, page.width-24)
        height: Math.min(page.height-24, settingsForm.implicitHeight+2*padding+66)
        padding: page.theme.inset
        onOpened: {
            settingsScroll.contentItem.contentY=0
            photoError=""
            birthday.text = Chat.birthday
            shortcut.text = Shell.showHotkey
            dark.checked = Shell.darkMode
            idle.text=String(Session.idleMinutes)
            notifications.checked = Shell.notificationsEnabled
            wheelSpeed.value = Shell.chatScrollSpeed
        }
        background: PanelSurface { color: page.theme.surface; radius: 18; border.color: page.theme.border }
        contentItem: ScrollView {
            ScrollBar.vertical: ChatScrollBar {}
            id: settingsScroll
            contentWidth: availableWidth
            clip:true
            ColumnLayout {
            id: settingsForm
            width: settingsScroll.availableWidth-12
            spacing: 10
            RowLayout {
                Layout.fillWidth:true
                Label { Layout.fillWidth:true; text:qsTr("Settings"); font.pixelSize:21; font.weight:Font.DemiBold }
                ActionButton { glyph:"close"; kind:"quiet"; hint:qsTr("Close"); onClicked:settings.close() }
            }
            Rectangle {
                Layout.fillWidth:true; implicitHeight:profileInfo.implicitHeight+28
                radius:16; color:page.theme.surfaceAlt
                ColumnLayout {
                    id:profileInfo; anchors.centerIn:parent; spacing:7
                    Avatar {
                        Layout.alignment: Qt.AlignHCenter
                        id:settingsAvatar
                        name:Session.displayName; userId:Session.userId; seed:Session.userId; size:80
                        Layout.topMargin:frameTop; Layout.bottomMargin:frameBottom
                        HoverHandler { cursorShape:Qt.PointingHandCursor }
                        TapHandler { onTapped:avatarPicker.open() }
                    }
                    Label { Layout.alignment:Qt.AlignHCenter; text:Session.displayName; textFormat:Text.PlainText; font.pixelSize:19; font.bold:true; Layout.maximumWidth:290; elide:Text.ElideRight }
                    Label { Layout.alignment:Qt.AlignHCenter; text:"@"+Session.loginName; color:page.theme.accent }
                    Label {
                        Layout.alignment:Qt.AlignHCenter; Layout.maximumWidth:290; elide:Text.ElideRight
                        text:Session.account.permissions?.organization || ""; visible:!!text; textFormat:Text.PlainText; color:page.theme.textMuted
                    }
                    RowLayout {
                        Layout.alignment:Qt.AlignHCenter
                        ActionButton { text:qsTr("Photo"); glyph:"image"; kind:"selected"; enabled:!Session.accountBusy; onClicked:avatarPicker.open() }
                        ActionButton { text:qsTr("Emoji"); kind:"selected"; enabled:!Session.accountBusy; onClicked:avatarEmoji.open() }
                        ActionButton {
                            objectName:"chooseFrame"; text:qsTr("Frame"); kind:"selected"
                            visible:settingsAvatar.premiumFrame
                            enabled:!Session.accountBusy
                            onClicked:framePicker.begin(settingsAvatar)
                        }
                        ActionButton {
                            glyph:"trash"; hint:qsTr("Remove"); kind:"quiet"
                            visible:!!settingsAvatar.picture
                            enabled:!Session.accountBusy; onClicked:settings.uploadAvatar("")
                        }
                    }
                }
            }
            EmojiPicker {
                id:avatarEmoji; objectName:"avatarEmoji"
                parent:Overlay.overlay; anchors.centerIn:parent
                onPicked:symbol=>{
                    const src=Emoji.symbols.get(symbol)
                    if (src) { settings.uploadAvatar(src,1,0.5,0.5); close() }
                }
            }
            Label { text:settings.photoError; visible:!!text; color:page.theme.danger; Layout.fillWidth:true; wrapMode:Text.Wrap }
            Toggle { id: dark; objectName: "darkMode"; text: qsTr("Dark theme") }
            RowLayout {
                Layout.fillWidth: true
                Label { text: qsTr("Chat scroll speed") }
                ValueSlider {
                    id: wheelSpeed; objectName: "chatScrollSpeed"
                    Accessible.name: qsTr("Chat scroll speed")
                    Layout.fillWidth: true; implicitWidth: 95
                    from: 25; to: 250; stepSize: 25; snapMode: Slider.SnapAlways
                }
                Label { Layout.preferredWidth: 44; horizontalAlignment: Text.AlignRight; text: Math.round(wheelSpeed.value)+"%" }
            }
            Rectangle { Layout.fillWidth:true; implicitHeight:1; color:page.theme.border }
            Label { text:qsTr("Privacy"); font.pixelSize:16; font.bold:true }
            RowLayout {
                Label { Layout.fillWidth:true; text:qsTr("Lock after inactivity") }
                Field { id:idle; objectName:"idleMinutes"; Layout.preferredWidth:76; validator:IntValidator { bottom:0; top:1440 } }
                Label { text:qsTr("min") }
                ActionButton { text:qsTr("Lock now"); onClicked:{ settings.close(); Session.lock() } }
            }
            Label { Layout.fillWidth:true; text:qsTr("0 disables automatic locking. Use Ctrl+L to lock with your login password."); color:page.theme.textMuted; wrapMode:Text.Wrap; font.pixelSize:12 }
            Toggle { id: notifications; objectName: "notifications"; text: qsTr("Message notifications") }
            RowLayout {
                Layout.fillWidth: true
                Toggle {
                    objectName: "startAtLogin"
                    enabled: Shell.installedClient
                    checked: Shell.startAtLogin
                    onClicked: Shell.startAtLogin = checked
                    text: qsTr("Start with Windows")
                }
                Item { Layout.fillWidth: true }
                Label { visible: !Shell.installedClient; text: qsTr("Installer only"); color: page.theme.textDim; font.pixelSize: 12 }
            }
            BirthdayPicker { id:birthday; Layout.fillWidth:true }
            Label {
                Layout.fillWidth:true; wrapMode:Text.Wrap; font.pixelSize:12; color:page.theme.textMuted
                text:qsTr("People on this network get a birthday reminder. Clear the date to opt out.")
            }
            Label { text: qsTr("Show window shortcut"); color: page.theme.textMuted }
            RowLayout {
                Layout.fillWidth:true
                Rectangle {
                    id:shortcut
                    objectName:"showShortcut"
                    property string text
                    activeFocusOnTab:true
                    Accessible.role:Accessible.EditableText
                    Accessible.name:qsTr("Show window shortcut")
                    Accessible.description:text
                    Layout.fillWidth:true; implicitHeight:42; radius:10
                    border.color:activeFocus ? page.theme.accent : page.theme.border
                    color:page.theme.surfaceAlt
                    Label {
                        anchors.centerIn:parent
                        text:shortcut.text || (shortcut.activeFocus ? qsTr("Press a key combination") : qsTr("Click to record shortcut"))
                        color:shortcut.text ? page.theme.text : page.theme.textMuted
                    }
                    TapHandler { onTapped:shortcut.forceActiveFocus() }
                    Keys.onPressed:event=>{
                        if ([Qt.Key_Tab,Qt.Key_Backtab,Qt.Key_Escape].includes(event.key)) return
                        event.accepted=true
                        if (event.key===Qt.Key_Delete || event.key===Qt.Key_Backspace) { text=""; return }
                        const parts=[]
                        if(event.modifiers & Qt.ControlModifier) parts.push("Ctrl")
                        if(event.modifiers & Qt.AltModifier) parts.push("Alt")
                        if(event.modifiers & Qt.ShiftModifier) parts.push("Shift")
                        if(event.modifiers & Qt.MetaModifier) parts.push("Meta")
                        if (!parts.length) return
                        if(event.key>=Qt.Key_F1 && event.key<=Qt.Key_F12) parts.push("F"+(event.key-Qt.Key_F1+1))
                        else if ((event.key>=Qt.Key_A && event.key<=Qt.Key_Z) || (event.key>=Qt.Key_0 && event.key<=Qt.Key_9)) parts.push(String.fromCharCode(event.key))
                        else return
                        text=parts.join("+")
                    }
                }
                ActionButton { text:qsTr("Clear"); enabled:!!shortcut.text; onClicked:shortcut.text="" }
            }
            Label {
                text: qsTr("Server   %1 · %2").arg(Session.serverHost).arg(Session.serverPort)
                Layout.fillWidth: true
                elide: Text.ElideRight
                textFormat: Text.PlainText
                color: page.theme.textMuted
            }
            }
        }
        footer:Item {
            implicitHeight:66
            Rectangle { width:parent.width; height:1; color:page.theme.border }
            RowLayout {
                anchors.right:parent.right
                anchors.rightMargin:settings.padding
                anchors.verticalCenter:parent.verticalCenter
                spacing:8
                ActionButton { text: qsTr("Cancel"); kind: "quiet"; onClicked: settings.close() }
                ActionButton {
                    text: qsTr("Save")
                    enabled: birthday.valid && idle.acceptableInput
                    kind: "primary"
                    onClicked: {
                        if (birthday.text !== Chat.birthday) Chat.personal("BIRTHDAY",0,false,birthday.text)
                        Session.idleMinutes=Number(idle.text)
                        Shell.darkMode = dark.checked
                        Shell.notificationsEnabled = notifications.checked
                        Shell.chatScrollSpeed = Math.round(wheelSpeed.value)
                        Shell.showHotkey = shortcut.text.trim()
                        settings.close()
                    }
                }
            }
        }
    }
    Rectangle {
        parent: page.Overlay.overlay
        visible: hideNotice.running && !Session.locked
        anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
        y: 16
        width: Math.min(page.width - 60, notice.implicitWidth + 46)
        height: notice.height + 24
        color: page.theme.surfaceHover
        radius: 12
        border.color: "#565977"
        Label {
            id: notice
            property bool isMessage: false
            anchors.centerIn: parent
            width: parent.width - 40
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }
        TapHandler { onTapped: hideNotice.stop() }
        Timer { id: hideNotice; interval: 4800 }
    }
}
