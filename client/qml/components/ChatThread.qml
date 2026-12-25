import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtMeet
import "../theme"
import "Emoji.js" as Emoji

ColumnLayout {
    id: root
    objectName: compact ? "roomChatThread" : "mainChatThread"
    property var conversation: Chat
    property bool compact: false
    readonly property Theme theme: Theme {}
    readonly property int inset: compact ? theme.gap : theme.inset
    readonly property string destination: root.conversation.activePeerId ? "p" + root.conversation.activePeerId : "c" + root.conversation.activeConversationId
    property var flashed: 0
    property string highlight: ""
    Timer { id: flashTimer; interval: 2000; onTriggered: { root.flashed=0; root.highlight="" } }
    function jump(id,term) {
        const chat=conversation.activeConversationId
        Qt.callLater(function() {
            if (!id || chat!==root.conversation.activeConversationId) return
            const index=root.conversation.messages.rowForMessage(id)
            if (index<0) return
            glide.stop()
            list.cancelFlick()
            root.highlight=term || ""
            root.flashed=id
            list.forceLayout()
            list.positionViewAtIndex(index,ListView.Center)
            flashTimer.restart()
        })
    }
    function marked(raw,term) {
        if (!term) return ""
        const escape=s=>s.replace(/&/g,"&amp;").replace(/</g,"&lt;").replace(/>/g,"&gt;").replace(/\n/g,"<br>")
        const pattern=new RegExp(term.replace(/[.*+?^${}()|[\]\\]/g,"\\$&"),"gi")
        let result="",start=0,hit
        while ((hit=pattern.exec(raw))!==null) {
            result+=escape(raw.slice(start,hit.index)) + '<span style="background-color:#ffdf72;color:#20182d">' + escape(hit[0]) + "</span>"
            start=pattern.lastIndex
        }
        return start ? result+escape(raw.slice(start)) : ""
    }
    component SelectionTint: Rectangle {
        required property bool chosen
        anchors.fill: parent; z: 2
        color: "#4499df"; opacity: chosen ? 0.42 : 0
        Behavior on opacity { NumberAnimation { duration: 140 } }
    }
    component MediaCorners: Item {
        anchors.fill: parent
        required property color fill
        z: 3
        id: corners
        Repeater {
            model: 4
            Canvas {
                required property int index
                width: 14; height: width
                x: index===0 || index===3 ? 0 : corners.width-width
                y: index<2 ? 0 : corners.height-height
                rotation: index*90
                property color ink: corners.fill
                onInkChanged: requestPaint()
                onPaint: {
                    const c=getContext("2d")
                    c.clearRect(0,0,width,height)
                    c.fillStyle=ink
                    c.beginPath()
                    c.moveTo(0,0)
                    c.lineTo(width,0)
                    c.arc(width,height,width,-Math.PI/2,-Math.PI,true)
                    c.closePath()
                    c.fill()
                }
            }
        }
    }
    property var playingId: 0
    property var drafts: ({})
    property var replyId: 0
    property string replyText
    property var target: ({})
    readonly property bool canReact: conversation.canSend || (!!conversation.activeSpace.channel
        && !!conversation.activeSpace.member && !conversation.activeSpace.archived)
    property var chosen: ({})
    readonly property int selectedCount: Object.keys(chosen).length
    property var deleting: []
    function react(id, emoji, current) {
        if (id && root.canReact) root.conversation.react(id, emoji === current ? "" : emoji)
    }
    function confirmDelete(ids) { deleting = ids; confirm.open() }
    Shortcut {
        sequence: "Escape"
        enabled: root.visible && root.selectedCount > 0 && !confirm.visible && !actions.visible
        onActivated: root.chosen = ({})
    }
    Shortcut {
        sequences: [StandardKey.Copy]
        enabled: root.visible && root.selectedCount > 0 && !composer.selectedText
        onActivated: root.conversation.copyText(Emoji.portable(root.conversation.messages.selectedText(root.chosen)))
    }
    Popup {
        id: members
        objectName: "reactionMembers"
        property var group: ({users: []})
        parent: Overlay.overlay
        width: Math.min(284,parent.width-16)
        height: Math.min(340,84 + 43 * group.users.length, parent.height-16)
        padding: 12
        margins: 8
        focus: true
        background: PanelSurface { radius: root.theme.radius; color: root.theme.surface; border.color: root.theme.border }
        contentItem: ColumnLayout {
            spacing: 8
            RowLayout {
                Image { sourceSize: Qt.size(24, 24); source: Emoji.symbols.get(members.group.emoji) || ""; Layout.preferredWidth: 24; Layout.preferredHeight: 24 }
                Label { text: qsTr("Reactions · %1").arg(members.group.users.length); font.weight: Font.DemiBold; Layout.fillWidth: true }
                ActionButton { kind: "quiet"; glyph: "close"; hint: qsTr("Close"); onClicked: members.close() }
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: members.group.users
                ScrollBar.vertical: ChatScrollBar {}
                delegate: RowLayout {
                    required property var modelData
                    width: ListView.view.width - 9; height: 43
                    spacing: 10
                    Avatar { size: 32; name: parent.modelData.name; userId:parent.modelData.id; seed: parent.modelData.id }
                    Label { Layout.fillWidth: true; text: parent.modelData.name; textFormat: Text.PlainText; elide: Text.ElideRight }
                }
            }
        }
    }
    component MessageAction: AppMenuItem {
        width: parent ? parent.width : 0
        implicitHeight: 34
        onClicked: actions.close()
    }
    MessageMenu {
        id: actions
        canReact: root.canReact
        current: root.target.current || ""
        onPicked: symbol => root.react(root.target.id,symbol,root.target.current)
        MessageAction {
            glyph: "reply"
            visible: root.conversation.canSend
            text: qsTr("Reply")
            onTriggered: {
                root.cancelEdit()
                root.replyId = root.target.id
                root.replyText = root.target.body
                root.focusInput()
            }
        }
        MessageAction {
            objectName:"editMessage"; glyph:"edit"; text:qsTr("Edit")
            visible:root.conversation.canSend && !!root.target.editable
            onTriggered:root.beginEdit(root.target)
        }
        MessageAction {
            glyph: "pin"
            visible: root.conversation.canSend
            text: root.target.pinned ? qsTr("Unpin") : qsTr("Pin")
            onTriggered: root.conversation.pinMessage(root.target.id, !root.target.pinned)
        }
        MessageAction { glyph: "copy"; text: qsTr("Copy text"); onTriggered: root.conversation.copyText(Emoji.portable(root.target.body)) }
        MessageAction {
            glyph: "trash"
            destructive: true
            visible: root.conversation.canSend && !!root.target.mine
            text: qsTr("Delete…")
            onTriggered: root.confirmDelete([root.target.id])
        }
        MessageAction {
            glyph: "check"
            objectName: "selectMessage"
            text: root.chosen[root.target.id] !== undefined ? qsTr("Deselect") : qsTr("Select")
            onTriggered: {
                const row=root.conversation.messages.rowForMessage(root.target.id)
                if (row>=0) root.chosen=root.conversation.messages.selection(row,row,root.chosen,root.chosen[root.target.id] === undefined)
            }
        }
    }
    AppDialog {
        id: confirm
        background: PanelSurface {}
        anchors.centerIn: Overlay.overlay
        title: root.deleting.length === 1 ? qsTr("Delete message for everyone?") :
               qsTr("Delete %1 messages for everyone?").arg(root.deleting.length)
        parent: Overlay.overlay
        implicitWidth: 410
        width: Math.min(implicitWidth, parent.width - 24)
        contentItem: ColumnLayout {
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("The messages will disappear from the chat. Server administrators can still read them in Audit.")
            }
        }
        modal: true
        confirmLabel:qsTr("Delete"); destructive:true
        onAccepted: {
            for (const id of root.deleting) root.conversation.deleteMessage(Number(id))
            root.chosen = ({})
        }
    }
    property string previous: ""
    property url draftImage
    readonly property bool hasImage: draftImage.toString().length > 0
    readonly property bool focusedChat: visible && !!Window.window && Window.window.active
                                    && Window.window.visible && Window.window.visibility !== Window.Minimized
    readonly property bool reading: focusedChat && !root.conversation.searchAnchor
    onFocusedChatChanged: Session.setChatFocused(root,focusedChat)
    function updateReader() {
        if (reading) root.conversation.visibleThread = root
        else if (root.conversation.visibleThread === root) root.conversation.visibleThread = null
    }
    onReadingChanged: updateReader()
    Component.onCompleted: {
        Session.setChatFocused(root,focusedChat)
        updateReader()
    }
    function removeImage() {
        if (hasImage) root.conversation.discardDraft(draftImage)
        draftImage = ""
    }
    Component.onDestruction: {
        if (root.conversation.visibleThread === root) root.conversation.visibleThread = null
        removeImage()
    }
    spacing: 0

    property var editingId:0
    property string beforeEdit:""
    function beginEdit(item) {
        if (!item?.id || hasImage || !conversation.canSend || recorded.visible) return
        if (!editingId) beforeEdit=composer.text
        replyId=0
        editingId=item.id
        composer.text=item.body
        composer.cursorPosition=composer.length
        focusInput()
    }
    function cancelEdit() {
        if (!editingId) return
        editingId=0
        composer.text=beforeEdit
        beforeEdit=""
        focusInput()
    }
    function pasteClipboard() {
        const plain=Shell.clipboardText()
        const decoded=Emoji.expand(plain,Session.account.emoji)
        // Some applications put both the glyph and a rendered bitmap on the
        // clipboard. Keep the text representation out of the upload queue.
        if (!editingId && !Emoji.onlyEmoji(decoded,Session.account.emoji)) {
            const image=conversation.pasteImage()
            if (image.toString()) { removeImage(); draftImage=image; return }
        }
        if (!decoded) return
        const pos=composer.selectionStart
        composer.remove(pos,composer.selectionEnd)
        composer.insert(pos,decoded)
        composer.cursorPosition=pos+decoded.length
    }
    function focusInput() { if (root.conversation.canSend) composer.forceActiveFocus() }
    function send() {
        if (!root.conversation.canSend) return
        if (editingId) {
            if(conversation.editMessage(editingId,Emoji.expand(composer.text,Session.account.emoji))) cancelEdit()
            return
        }
        if (hasImage) {
            root.conversation.sendFile(draftImage)
            draftImage = ""
            focusInput()
        }
        if (composer.text.trim()) {
            root.conversation.sendText(Emoji.expand(composer.text,Session.account.emoji), replyId)
            replyId = 0
            composer.clear()
            focusInput()
            Qt.callLater(list.followNew)
        }
    }
    onVisibleChanged: if (!visible) {
        if (root.conversation) root.conversation.finishVoice(false)
        playingId = 0
        if (emojis) emojis.close()
        if (actions) actions.close()
    }
    onDestinationChanged: {
        if (members) members.close()
        playingId = 0
        replyId = 0
        root.chosen = ({})
        if (actions) actions.close()
        if (confirm) confirm.close()
        if (emojis) emojis.close()
        removeImage()
        if (editingId && composer) cancelEdit()
        if (previous && composer)
            drafts[previous] = composer.text
        previous = destination
        if (composer)
            composer.text = drafts[destination] || ""
    }

    FileDialog {
        id: picker
        property string recipient
        title: qsTr("Send file")
        onAccepted: {
            if (recipient === root.destination)
                root.conversation.sendFile(selectedFile)
        }
    }
    Connections {
        target: root.conversation
        function onMessageDeleted(id) {
            if (root.target.id===id) actions.close()
            if (root.playingId === id) root.playingId = 0
            if (root.editingId===id) root.cancelEdit()
            if (root.replyId === id) root.replyId = 0
            const keep = Object.assign({},root.chosen)
            delete keep[id]
            root.chosen = keep
        }
        function onHistoryReady() {
            if (root.conversation.searchAnchor) root.jump(root.conversation.searchAnchor,root.conversation.matchTerm)
            else Qt.callLater(list.positionViewAtEnd)
            Qt.callLater(list.enablePaging)
        }
        function onPinnedHere(id) { root.jump(id,"") }
    }
    Connections {
        target: root.conversation.messages
        property bool follow: true
        function onModelReset() { list.pagingReady=false; prefetch.stop(); glide.stop(); root.chosen = ({}); root.flashed=0; root.highlight="" }
        function onRowsAboutToBeInserted(parent, first, last) {
            list.animateNew = first === list.count && first === last
            follow = list.count === 0 || (!scroller.pressed && !glide.running && list.remaining < 18) || (glide.running && glide.to >= list.originY+list.contentHeight+list.bottomMargin-list.height-2)
        }
        function onRowsInserted(parent, first, last) {
            // Leave the viewport anchored when earlier history is prepended.
            if (follow && first > 0 && !root.flashed && !root.conversation.searchAnchor) Qt.callLater(list.followNew)
        }
    }
    RowLayout {
        visible: !!root.conversation.searchAnchor
        Layout.fillWidth: true
        Layout.leftMargin: root.inset
        Layout.rightMargin: root.inset
        Glyph { name: "search"; color: root.theme.accent; size: 16 }
        Label {
            text: qsTr("Search result")
            color: root.theme.accent
            Layout.fillWidth: true
            elide: Text.ElideRight
        }
        ActionButton {
            objectName: "backToLatest"
            kind: "quiet"
            text: qsTr("Back to latest")
            onClicked: root.conversation.returnToLatest()
        }
    }
    RowLayout {
        visible: root.selectedCount > 0
        Layout.fillWidth: true
        Layout.margins: root.theme.gapSm
        spacing: root.theme.gapSm
        ActionButton { glyph: "close"; hint: qsTr("Clear selection"); onClicked: root.chosen = ({}) }
        Label {
            text: qsTr("%1 selected").arg(root.selectedCount)
            elide: Text.ElideRight
            Layout.fillWidth: true
            font.bold: true
        }
        ActionButton { text: qsTr("Copy"); onClicked: root.conversation.copyText(Emoji.portable(root.conversation.messages.selectedText(root.chosen))) }
        ActionButton {
            text: qsTr("Delete"); kind: "danger"
            visible: root.conversation.canSend && Object.keys(root.chosen).every(id => root.chosen[id])
            onClicked: root.confirmDelete(Object.keys(root.chosen))
        }
    }
    Rectangle {
        id: pinBar
        Popup {
            id:pinPopup; objectName:"pinPopup"
            parent:Overlay.overlay; anchors.centerIn:parent; modal:true
            width:Math.min(430,parent.width-24); padding:16
            background:PanelSurface {}
            contentItem:ColumnLayout {
                spacing:8
                RowLayout {
                    Label { Layout.fillWidth:true; text:qsTr("Pinned messages"); color:root.theme.text; font.bold:true; font.pixelSize:17 }
                    ActionButton { glyph:"close"; kind:"quiet"; onClicked:pinPopup.close() }
                }
                Label {
                    Layout.fillWidth:true; wrapMode:Text.Wrap; color:root.theme.textMuted
                    text:qsTr("Drag a handle to change your order. Click a message to jump to it.")
                }
                ListView {
                    id:pinList; Layout.fillWidth:true
                    Layout.preferredHeight:Math.min(340,pinPopup.parent.height-165,contentHeight)
                    model:pinBar.pins; clip:true; spacing:4
                    ScrollBar.vertical:ChatScrollBar {}
                    delegate:Rectangle {
                        id:pinRow
                        required property int index
                        required property var modelData
                        width:pinList.width-8; height:50; radius:9
                        color:pinHover.hovered ? root.theme.surfaceHover : root.theme.surfaceAlt
                        HoverHandler { id:pinHover }
                        RowLayout {
                            anchors.fill:parent; anchors.margins:6
                            PinGrip {
                                objectName:"pinMessageGrip-"+pinRow.index
                                view:pinList; pinIndex:pinRow.index; count:pinList.count
                                icon:"grip"; title:pinRow.modelData.preview; stride:pinRow.height+pinList.spacing
                                onDropped:(from,to)=>root.conversation.moveMessagePin(from,to)
                            }
                            Label {
                                Layout.fillWidth:true; Layout.fillHeight:true; verticalAlignment:Text.AlignVCenter
                                text:pinRow.modelData.preview; textFormat:Text.PlainText; elide:Text.ElideRight
                                color:root.theme.text
                                TapHandler { onTapped:{ pinPopup.close(); root.conversation.visitPin(pinRow.modelData.id) } }
                            }
                            ActionButton {
                                visible:root.conversation.canSend; glyph:"close"; kind:"quiet"; hint:qsTr("Unpin")
                                onClicked:root.conversation.pinMessage(pinRow.modelData.id,false)
                            }
                        }
                    }
                }
            }
        }
        objectName: "pinBar"
        readonly property var pins:root.conversation.messagePins || []
        readonly property var pin:pins[0] || root.conversation.messages.latestPin
        property var dismissed: 0
        visible: !!pin.id && pin.id !== dismissed
        onPinChanged: if (!pin.id) dismissed = 0
        Layout.fillWidth: true
        implicitHeight: 48
        color: pinMouse.containsMouse ? root.theme.surfaceHover : root.theme.surface
        Rectangle {
            x: root.inset
            anchors.verticalCenter: parent.verticalCenter
            height: 30
            width: 3
            radius: 2
            color: root.theme.accent
        }
        Column {
            x: root.inset + root.theme.gap
            width: parent.width - x - root.inset - 100
            anchors.verticalCenter: parent.verticalCenter
            Label { text: pinBar.pins.length>1 ? qsTr("Pinned messages · %1").arg(pinBar.pins.length) : qsTr("Pinned message"); color: root.theme.accent; font.weight: Font.DemiBold; font.pixelSize: 12 }
            Label {
                width: parent.width
                text: pinBar.pin.preview || ""
                textFormat: Text.PlainText
                color: root.theme.text
                elide: Text.ElideRight
            }
        }
        MouseArea {
            id: pinMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.conversation.visitPin(pinBar.pin.id)
        }
        ActionButton {
            objectName:"managePins"; visible:pinBar.pins.length>1
            anchors.right:parent.right; anchors.rightMargin:54; anchors.verticalCenter:parent.verticalCenter
            glyph:"grip"; kind:"quiet"; hint:qsTr("View and reorder pins")
            onClicked:pinPopup.open()
        }
        ActionButton {
            anchors.right:parent.right; anchors.rightMargin:8; anchors.verticalCenter:parent.verticalCenter
            glyph:"close"; kind:"quiet"; hint:qsTr("Hide pinned message")
            onClicked:pinBar.dismissed=pinBar.pin.id
        }
    }
    Item {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Rectangle { anchors.fill: parent; color: root.theme.chatBg }
        ListView {
            id: list
            objectName: "messageList"
            anchors.fill: parent
            reuseItems: true
            cacheBuffer: 480
            interactive: !sweep.active
            boundsBehavior: Flickable.StopAtBounds
            function scrollTo(y) {
                glide.stop()
                glide.to = Math.max(originY - topMargin, Math.min(originY + contentHeight + bottomMargin - height, y))
                glide.start()
            }
            function followNew() {
                if (moving || sweep.active || scroller.pressed || middleScroll.scrolling) return
                forceLayout()
                scrollTo(originY + contentHeight + bottomMargin - height)
            }
            NumberAnimation {
                id: glide
                target: list
                property: "contentY"
                easing.type: Easing.OutCubic
                duration: 180
            }
            onMovementStarted: glide.stop()
            property bool animateNew: false
            add: Transition {
                id: appear
                enabled: list.animateNew
                ParallelAnimation {
                    NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 175 }
                    NumberAnimation { property: "y"; from: appear.ViewTransition.destination.y + 12; to: appear.ViewTransition.destination.y; duration: 200; easing.type: Easing.OutCubic }
                }
            }
            readonly property real remaining: contentHeight + bottomMargin - (contentY - originY) - height
            onHeightChanged: if (remaining < 18 && !scroller.pressed && !glide.running && !moving && !root.flashed && !root.conversation.searchAnchor) Qt.callLater(positionViewAtEnd)
            clip: true
            spacing: 2
            // A newly sized section can change contentHeight during a layout
            // pass. Apply its bottom alignment only after that pass finishes.
            Binding on topMargin {
                delayed: true
                value: Math.max(0,list.height-list.contentHeight-list.bottomMargin)
            }
            bottomMargin: 10
            model: root.conversation.messages
            section.property: "dayKey"
            section.criteria: ViewSection.FullString
            section.labelPositioning: ViewSection.InlineLabels | ViewSection.CurrentLabelAtStart
            section.delegate: Item {
                required property string section
                objectName: "date-" + section
                width: list.width
                height: 41
                z: 8
                Rectangle {
                    anchors.centerIn: parent
                    radius: 13
                    height: 25
                    width: day.implicitWidth+28
                    color: root.theme.dark ? "#1e2c3a" : "#ae647e90"
                    Label {
                        id: day
                        anchors.centerIn: parent
                        text: {
                            const d=Date.fromLocaleString(Qt.locale("en_US"),parent.parent.section,"yyyy-MM-dd")
                            return isNaN(d.getTime()) ? "" : Qt.formatDate(d,d.getFullYear()===new Date().getFullYear() ? "MMMM d" : "MMMM d, yyyy")
                        }
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        color: "white"
                    }
                }
            }
            MiddleScroll { id:middleScroll; objectName:"chatMiddle"; view:list; onStarted:glide.stop() }
            ScrollBar.vertical: ChatScrollBar {
                id: scroller
                objectName: "chatScroll"
                onPressedChanged: if (pressed) { glide.stop(); list.cancelFlick() }
            }
            Keys.onPressed: event => {
                if (event.key===Qt.Key_PageUp || event.key===Qt.Key_PageDown) {
                    list.scrollTo(list.contentY + list.height * (event.key===Qt.Key_PageUp ? -0.9 : 0.9))
                    event.accepted=true
                }
            }
            property bool pagingReady: false
            function enablePaging() {
                pagingReady=true
                prefetch.start()
            }
            function schedulePage() {
                if (pagingReady && !prefetch.running) prefetch.start()
            }
            onContentYChanged: schedulePage()
            onCountChanged: schedulePage()
            onVisibleChanged: if (visible) schedulePage()
            Timer {
                id: prefetch
                // Throttle, don't debounce. Fast wheel/flick input must still
                // start the next request while the user is moving.
                interval: 24
                onTriggered: {
                    if (!list.visible || !list.pagingReady || !list.count || sweep.active) return
                    const top=list.contentY-list.originY
                    const margin=Math.max(1200,list.height*2)
                    const older=root.conversation.hasMoreMessages && top<margin
                    const newer=root.conversation.hasNewer && list.remaining<margin
                    if (older && (!newer || top<=list.remaining)) root.conversation.loadMore()
                    else if (newer) root.conversation.loadNewer()
                }
            }
            delegate: Item {
                id: row
                objectName: "chatRow-" + index
                required property var model
                required property int index
                readonly property bool flashing: !!root.flashed && model.messageId===root.flashed
                readonly property bool selected: root.chosen[model.messageId] !== undefined
                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin:-2; anchors.bottomMargin:-2
                    color: root.theme.primary
                    opacity: row.flashing && !root.selectedCount ? 0.25 : 0
                    Behavior on opacity { NumberAnimation { duration: row.flashing ? 110 : 280 } }
                }
                Rectangle {
                    objectName: "selectionCircle-" + row.index
                    width: 21; height: width; radius: width/2
                    anchors.right: parent.right; anchors.rightMargin: 12
                    anchors.bottom: parent.bottom
                    border.width: 2; border.color: root.theme.dark ? "#15212f" : "#c3d1df"
                    color: row.selected ? "#519de1" : root.theme.dark ? "#1c2b39" : "#f1f6fa"
                    scale: root.selectedCount && row.model.messageId && !row.model.deleted ? 1 : 0
                    Behavior on scale { NumberAnimation { duration:160; easing.type:Easing.OutBack } }
                    Behavior on color { ColorAnimation { duration:130 } }
                    Glyph {
                        anchors.centerIn: parent; name:"check"; color:"white"; size:14
                        scale:row.selected ? 1 : 0
                        Behavior on scale { NumberAnimation { duration:160; easing.type:Easing.OutBack } }
                    }
                }
                readonly property bool media: imageFile || videoFile
                readonly property bool overlayTime: media && !reactionList.length
                readonly property int gutter: root.compact ? 12 : 18
                property real rightInset: root.selectedCount ? 45 : gutter
                Behavior on rightInset { NumberAnimation { duration: 165; easing.type: Easing.OutCubic } }
                readonly property bool failed: !!model.failure
                readonly property bool first: model.startsGroup
                readonly property bool last: model.endsGroup
                readonly property int before: first && index>0 && ListView.previousSection===model.dayKey ? 6 : 0
                TapHandler {
                    enabled: !!row.model.messageId && !row.model.deleted
                    onTapped: (point,button) => {
                        if (root.selectedCount || (point.modifiers & Qt.ControlModifier))
                            root.chosen = root.conversation.messages.selection(row.index,row.index,root.chosen,!row.selected)
                    }
                }
                readonly property bool mine: model.fromMe
                readonly property var reactionList: model.reactions || []
                readonly property bool inlineStamp: !reactionList.length && !attachment && !message.singleEmoji
                    && message.lastRight + stamp.implicitWidth + 10 <= body.width+1
                readonly property bool attachment: !!model.fileId
                readonly property bool imageFile: attachment && (model.mime || "").startsWith("image/")
                readonly property bool voiceFile: attachment && (model.mime || "").startsWith("audio/")
                readonly property bool videoFile: attachment && !voiceFile && (model.mime || "").startsWith("video/")
                ListView.onPooled: photo.pooled = true
                ListView.onReused: { photo.pooled = false; message.deselect() }
                width: list.width
                height: bubble.height + row.before + (row.failed ? failTools.height+5 : 0)
                MouseArea {
                    z:5; anchors.fill:parent
                    enabled:root.selectedCount>0
                    cursorShape:Qt.PointingHandCursor
                }
                Loader {
                    id: failTools
                    active: row.failed
                    anchors.right: bubble.right
                    anchors.top: bubble.bottom
                    anchors.topMargin: 4
                    sourceComponent: Row {
                        spacing: 6
                        Label { text: qsTr("Not sent"); font.pixelSize:12; color:root.theme.danger; anchors.verticalCenter:parent.verticalCenter }
                        ActionButton {
                            text:qsTr("Retry"); kind:"quiet"; glyph:"refresh"; hint:row.model.failure || ""
                            enabled:root.conversation.canSend
                            implicitHeight:30; font.pixelSize:12
                            onClicked:root.conversation.retryMessage(row.model.clientId)
                        }
                        ActionButton {
                            glyph:"trash"; kind:"quiet"; hint:qsTr("Remove failed message")
                            implicitHeight:30; implicitWidth:32
                            onClicked:root.conversation.discardFailed(row.model.clientId)
                        }
                    }
                }
                Rectangle {
                    id: bubble
                    objectName: "bubble-" + row.index
                    y: row.before
                    x: row.mine ? row.width - row.rightInset - width : row.gutter
                    readonly property real natural: message.singleEmoji ? 72 : Math.max(message.implicitWidth,
                         lastLine.advanceWidth + (row.reactionList.length || message.singleEmoji ? 0 : stamp.implicitWidth + 12))
                    width: Math.min(row.width-row.gutter-row.rightInset, row.width*(root.compact ? 0.95 : 0.79),
                                    Math.ceil(Math.max(row.reactionList.length>1 ? 260 : row.reactionList.length ? stamp.implicitWidth+100 : 0,
                                        row.attachment ? 300 : row.model.transferKind ? Math.max(192,natural+19) : natural+19,
                                        author.visible ? author.implicitWidth+26 : 0, row.model.replyId ? 172 : 0,
                                        row.model.pinned ? 122 : 0, stamp.implicitWidth+24)))
                    height: row.media ? body.implicitHeight : Math.max(34,body.implicitHeight+12)
                    color: row.selected ? (root.theme.dark ? (row.mine ? "#3074a8" : "#244b6b") : "#b6dff9")
                                        : message.singleEmoji ? "transparent" : row.mine ? root.theme.bubbleOut : root.theme.bubbleIn
                    Behavior on color { ColorAnimation { duration: 140 } }
                    radius: root.theme.bubbleRadius
                    topRightRadius: row.mine && !row.first && !row.media ? 5 : radius
                    topLeftRadius: !row.mine && !row.first && !row.media ? 5 : radius
                    bottomRightRadius: row.mine && !row.media ? (row.last ? 0 : 5) : radius
                    bottomLeftRadius: !row.mine && !row.media ? (row.last ? 0 : 5) : radius
                    MessageTail { visible: row.last && !row.media && !message.singleEmoji; outgoing: row.mine; fill: bubble.color }
                    TextMetrics {
                        id: lastLine
                        font: message.font
                        text: message.raw.slice(message.raw.lastIndexOf("\n")+1)
                    }
                    Column {
                        id: body
                        z: 1
                        width: parent.width - (row.media ? 0 : 19)
                        x: row.media ? 0 : 11
                        y: row.media ? 0 : 6
                        spacing: row.media ? 0 : 2
                        RowLayout {
                            id: author
                            x: row.media ? 9 : 0
                            visible: row.first && !root.conversation.activePeerId && (!row.mine || !!root.conversation.activeSpace.id)
                            width: parent.width
                            spacing: 5
                            Label {
                                text: author.visible ? root.conversation.nameForUser(row.model.fromUserId) : ""
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                textFormat: Text.PlainText
                                color: root.theme.accent
                                Layout.maximumWidth: Math.max(36,author.width - (tag.visible ? tag.implicitWidth + 5 : 0))
                                elide: Text.ElideRight
                            }
                            AccountBadge { id: tag; userId: row.model.fromUserId }
                            Item { Layout.fillWidth: true }
                        }
                        Label {
                            visible: row.model.pinned
                            text: qsTr("Pinned")
                            color: root.theme.dark ? "#cbdaff" : root.theme.accent
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                        Rectangle {
                            visible: !!row.model.replyId
                            width: parent.width
                            height: 30
                            radius: 6
                            color: root.theme.dark ? "#22000000" : "#14000000"
                            Rectangle { width: 3; height: parent.height; radius: 2; color: root.theme.accent }
                            Label {
                                anchors.fill: parent
                                anchors.leftMargin: 9
                                text: row.model.replyPreview || qsTr("Original message unavailable")
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                verticalAlignment: Text.AlignVCenter
                                font.pixelSize: 13
                            }
                        }
                        Row {
                            visible:!!row.model.transferKind && !row.model.deleted
                            spacing:7
                            Coin { visible:row.model.transferKind==="credit"; size:20 }
                            Glyph { visible:row.model.transferKind==="gift"; name:"gift"; size:20; color:root.theme.accent }
                            Label {
                                anchors.verticalCenter:parent.verticalCenter
                                text:row.model.transferKind==="credit" ? qsTr("Credit transfer") : qsTr("Gift")
                                color:root.theme.accent; font.weight:Font.DemiBold
                            }
                        }
                        TextEdit {
                            font.family: Qt.platform.os === "windows" ? "Segoe UI" : Qt.application.font.family
                            id: message
                            Keys.onPressed: event => Emoji.copySelection(event,message,Shell,inlineBody)
                            visible: !row.attachment
                            width: singleEmoji ? 72 : parent.width
                            height:singleEmoji ? 74 : implicitHeight
                            anchors.horizontalCenter: parent.horizontalCenter
                            readonly property string raw: row.model.deleted ? qsTr("Message deleted") : row.model.text
                            readonly property string markedBody: !singleEmoji && row.flashing ? root.marked(raw,root.highlight) : ""
                            readonly property var inlineBody: singleEmoji || markedBody || !visible ? null : Emoji.inlineMessage(raw,Session.account.emoji,20,Screen.devicePixelRatio)
                            readonly property string formatted: markedBody || inlineBody?.html || ""
                            // Pooled delegates can switch from emoji markup to plain
                            // text while pending rows are confirmed. Never reinterpret
                            // a previous rich document as the next message's text.
                            objectName: "messageBody-"+row.index
                            text: singleEmoji || !raw ? "" : '<span style="white-space:pre-wrap">'+(formatted || Emoji.escapeText(raw))+'</span>'
                            font.italic: row.model.deleted
                            textFormat: TextEdit.RichText
                            selectByMouse: true
                            readOnly: true
                            wrapMode: TextEdit.Wrap
                            color: singleEmoji ? "transparent" : root.theme.text
                            Image {
                                anchors.centerIn: parent
                                objectName: message.singleEmoji ? "messageEmoji-"+row.index : ""
                                width: 68; height: 68; smooth:true; mipmap:true
                                source: message.emojiImage
                            }
                            readonly property string emojiImage:!row.attachment && !row.model.deleted && raw.length<=128 ? Emoji.source(raw.trim(),Session.account.emoji) : ""
                            readonly property bool singleEmoji:!!emojiImage
                            font.pixelSize: singleEmoji ? 64 : 14
                            readonly property real lastRight: {
                                if (lineCount<1 || width<=0) return 0
                                return lineCount===1 ? implicitWidth : positionToRectangle(length).x
                            }
                        }
                        ChatPhoto {
                            id: photo
                            mediaChat: root.conversation
                            SelectionTint { chosen: row.selected }
                            Loader {
                                anchors.fill: parent
                                active: photo.visible && !photo.pooled
                                sourceComponent: MediaCorners { fill: root.theme.chatBg }
                            }
                            fileName: row.model.fileName || ""
                            visible: row.imageFile
                            fileId: row.imageFile ? row.model.fileId : ""
                            width: parent.width
                            height: Math.min(300, Math.max(85, width * ratio))
                        }
                        Loader {
                            width: parent.width
                            height: active ? Math.max(120, width * 9 / 16) : 0
                            active: row.videoFile && !photo.pooled
                            visible: active
                            sourceComponent: ChatVideo {
                                mediaChat: root.conversation
                                fileName:row.model.fileName
                                MediaCorners { fill: root.theme.chatBg }
                                SelectionTint { chosen: row.selected }
                                fileId: row.model.fileId
                                selected: !!row.model.messageId && root.playingId === row.model.messageId
                                inView: root.visible && !!root.Window.window && root.Window.window.visible && root.Window.window.visibility !== Window.Minimized && row.y + row.height > list.contentY && row.y < list.contentY + list.height
                                onStartPlayback: root.playingId = row.model.messageId
                                onStopPlayback: root.playingId = 0
                            }
                        }
                        Loader {
                            width: parent.width
                            height: active ? 48 : 0
                            active: row.voiceFile && !photo.pooled
                            visible: active
                            sourceComponent: VoicePlayer {
                                mediaChat: root.conversation
                                note:row.model.fileName.startsWith("Voice-") && row.model.fileName.endsWith(".ogg") && row.model.fileSize<=4194304
                                fileId: row.model.fileId
                                selected: !!row.model.messageId && root.playingId === row.model.messageId
                                onStart: root.playingId = row.model.messageId
                                onStop: root.playingId = 0
                            }
                        }
                        RowLayout {
                            visible: row.attachment && !row.media
                            width: parent.width
                            spacing: root.theme.gapSm
                            Glyph { name: "file"; size: 23; visible: !row.imageFile && !row.videoFile && !row.voiceFile; color: root.theme.text }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    Layout.fillWidth: true
                                    readonly property string markedName: row.flashing ? root.marked(row.model.fileName || "",root.highlight) : ""
                                    text: markedName || (row.voiceFile && row.model.fileName.startsWith("Voice-") ? qsTr("Voice message") : row.model.fileName)
                                    textFormat: markedName ? Text.RichText : Text.PlainText
                                    elide: Text.ElideMiddle
                                    font.weight: Font.DemiBold
                                }
                                Label { text: root.theme.formatBytes(row.model.fileSize); font.pixelSize: 12 }
                            }
                            ActionButton {
                                glyph: "download"
                                hint: qsTr("Save to Downloads")
                                implicitHeight: 35
                                onClicked: root.conversation.downloadAttachment(row.model.fileId, row.model.fileName)
                            }
                        }
                        Flow {
                            id: chips
                            readonly property bool sharedLine: row.reactionList.length > 0 && parent.width >= 75 + stamp.implicitWidth
                            width: parent.width - (sharedLine ? stamp.implicitWidth + 6 : 0)
                            visible: row.reactionList.length > 0
                            spacing: root.theme.gapXs
                            Repeater {
                                model: row.reactionList
                                delegate: Rectangle {
                                    required property var modelData
                                    readonly property bool mine: modelData.emoji === row.model.myReaction
                                    id: chip
                                    objectName: "reactionChip-" + modelData.emoji
                                    width: reaction.implicitWidth + 10; height: 26; radius: 13
                                    color: mine ? (root.theme.dark ? "#185987" : "#eefaff")
                                                : (root.theme.dark ? "#20293b" : "#ffffff")
                                    border.color: mine ? (root.theme.dark ? "#72cff8" : "#4594ce") : root.theme.border
                                    Row {
                                        id: reaction
                                        anchors.centerIn: parent
                                        height: parent.height
                                        spacing: 2
                                        Image {
                                            objectName: "reactionIcon"
                                            width: 20; height: 20
                                            anchors.verticalCenter: parent.verticalCenter
                                            sourceSize: Qt.size(width, height)
                                            source: Emoji.symbols.get(chip.modelData.emoji) || ""
                                        }
                                        Row {
                                            spacing: -5
                                            anchors.verticalCenter: parent.verticalCenter
                                            Repeater {
                                                model: chip.modelData.count > 3 ? [] : chip.modelData.users
                                                delegate: Avatar {
                                                    required property var modelData
                                                    objectName: "reactionAvatar"
                                                    allowFrame: false
                                                    size: 20
                                                    userId:modelData.id
                                                    seed: modelData.id
                                                    name: modelData.name
                                                    border.color: chip.color
                                                    border.width: 1
                                                }
                                            }
                                        }
                                        Label {
                                            visible: chip.modelData.count > 3
                                            height: parent.height
                                            verticalAlignment: Text.AlignVCenter
                                            text: String(chip.modelData.count)
                                            font.weight: Font.DemiBold
                                            color: root.theme.dark ? "white" : "#175a91"
                                        }
                                    }
                                    Accessible.name: qsTr("%1 · %2 reactions").arg(modelData.emoji).arg(modelData.count)
                                    NumberAnimation on scale { from: 0.72; to: 1; duration: 160; easing.type: Easing.OutCubic }
                                    TapHandler {
                                        enabled:root.canReact && !root.selectedCount
                                        acceptedButtons:Qt.LeftButton
                                        onTapped:root.conversation.react(row.model.messageId, chip.mine ? "" : chip.modelData.emoji)
                                    }
                                    HoverHandler { cursorShape:Qt.PointingHandCursor }
                                    MouseArea {
                                        anchors.fill:parent
                                        acceptedButtons:Qt.RightButton
                                        onClicked: mouse => {
                                            const pos = mapToItem(members.parent,mouse.x,mouse.y)
                                            members.group = chip.modelData
                                            members.x = Math.max(8,Math.min(pos.x,members.parent.width-members.width-8))
                                            members.y = pos.y + members.height < members.parent.height ? pos.y : Math.max(8,pos.y-members.height)
                                            members.open()
                                        }
                                    }
                                }
                            }
                        }
                        Item {
                            width: parent.width
                            height: row.inlineStamp || chips.sharedLine || row.overlayTime ? 1 : stamp.implicitHeight
                            Rectangle {
                                anchors.fill: stamp; anchors.margins:-4
                                visible: row.overlayTime; radius:9; color:"#a4091626"
                            }
                            Row {
                                id: stamp
                                objectName: "time-" + row.index
                                anchors.bottomMargin: chips.sharedLine ? 5 : row.overlayTime ? (row.videoFile ? 48 : 10) : -2
                                anchors.right: parent.right; anchors.rightMargin: row.media ? 10 : -1
                                anchors.bottom: parent.bottom; spacing:8
                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: row.overlayTime || (row.selected && root.theme.dark) ? "white" :
                                           root.theme.dark ? (row.mine ? "#83b4df" : "#7595af") :
                                           (row.mine ? "#396995" : "#607489")
                                    font.pixelSize: 13
                                    text: (row.model.edited && !row.model.deleted ? qsTr("edited ") : "")+Qt.formatTime(new Date(Number(row.model.timestamp)), "h:mm AP")
                                }
                                Glyph {
                                    objectName: "delivery-" + row.index
                                    visible: row.mine && !row.model.deleted
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: row.failed ? "warning" : row.model.pending ? "clock" : row.model.seen ? "receipt" : "sent"
                                    size: row.model.pending || row.failed ? 13 : 18
                                    color: row.failed ? root.theme.danger : row.overlayTime || (row.selected && root.theme.dark) ? "white"
                                           : root.theme.dark ? (row.model.pending ? "#86afd4" : "#67bbff") : "#1674bf"
                                    Accessible.name: row.failed ? qsTr("Failed") : row.model.pending ? qsTr("Pending") : row.model.seen ? qsTr("Read") : qsTr("Sent")
                                }
                            }
                        }
                    }
                    Rectangle {
                        visible: row.media && row.flashing && !!fileMatch.text
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width-18; height: fileMatch.implicitHeight+12
                        radius: 8; z: 3; color: "#d0111728"
                        Label {
                            id: fileMatch
                            anchors.centerIn: parent
                            width: parent.width-14
                            text: row.media && row.flashing ? root.marked(row.model.fileName || "",root.highlight) : ""
                            textFormat: Text.RichText
                            wrapMode: Text.Wrap
                            color: "white"
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }
                    Row {
                        visible: row.media; spacing:4; z:2
                        anchors.top:parent.top; anchors.right:parent.right; anchors.margins:5
                        ActionButton {
                            visible:row.videoFile; implicitHeight:32; ink:"white"
                            background: Rectangle { color:"#98081624"; radius:16 }
                            glyph:"expand"; hint:qsTr("Open in video player")
                            onClicked:Explorer.openMedia(root.conversation.attachmentUrl(row.model.fileId), row.model.fileName)
                        }
                        ActionButton {
                            glyph:"download"; implicitHeight:32; ink:"white"; hint:qsTr("Save to Downloads")
                            background: Rectangle { color:"#98081624"; radius:16 }
                            onClicked:root.conversation.downloadAttachment(row.model.fileId,row.model.fileName)
                        }
                    }
                    TapHandler {
                        enabled: !root.selectedCount && !!row.model.messageId && !row.model.deleted
                        onLongPressed: root.chosen = root.conversation.messages.selection(row.index,row.index,root.chosen,!row.selected)
                        onDoubleTapped: point => {
                            if (!row.media && (!chips.visible || point.position.y<chips.y+body.y))
                                root.react(row.model.messageId,"❤️",row.model.myReaction)
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.RightButton
                        enabled: !!row.model.messageId && !row.model.deleted
                        onClicked: mouse => {
                            root.target = { id: row.model.messageId, current: row.model.myReaction, body: row.model.text || row.model.fileName,
                                            mine: row.mine, editable:row.mine && !row.attachment && !!row.model.text && !row.model.transferKind, pinned: row.model.pinned }
                            actions.showAt(parent, mouse.x, mouse.y)
                        }
                    }
                }
            }
            Label {
                anchors.centerIn: parent
                visible: !list.count
                text: qsTr("No messages yet")
                color: root.theme.textDim
            }
        }
        Item {
            anchors.fill: list
            anchors.rightMargin: scroller.visible ? scroller.width : 0
            WheelHandler {
                target: null
                onWheel: event => {
                    const delta = (event.pixelDelta.y || event.angleDelta.y * 0.72) * Shell.chatScrollSpeed / 100
                    if (!delta) return
                    event.accepted = true
                    if (event.pixelDelta.y) {
                        glide.stop()
                        list.contentY = Math.max(list.originY-list.topMargin,
                            Math.min(list.originY+list.contentHeight+list.bottomMargin-list.height,list.contentY-delta))
                    } else list.scrollTo((glide.running ? glide.to : list.contentY) - delta)
                }
            }
            DragHandler {
                id: sweep
                target: null
                acceptedDevices: PointerDevice.Mouse
                xAxis.enabled: false
                property var saved: ({})
                property int first: -1
                property int last: -1
                property bool selecting: true
                function rowAt(p) {
                    const y = Math.min(list.height - 1,Math.max(0,p.y)) + list.contentY
                    return list.indexAt(list.width/2,y)
                }
                function extend() {
                    const i = rowAt(centroid.position)
                    if (i < 0 || first < 0 || i === last) return
                    last = i
                    root.chosen = root.conversation.messages.selection(first,i,saved,selecting)
                }
                onActiveChanged: {
                    if (!active) { first = -1; last = -1; return }
                    glide.stop()
                    first = rowAt(centroid.pressPosition)
                    const start = list.itemAtIndex(first)
                    if (!start) { first = -1; return }
                    saved = root.chosen
                    selecting = !start.selected
                    extend()
                }
                onCentroidChanged: if (active) extend()
            }
            Timer {
                running: sweep.active
                interval: 16; repeat: true
                onTriggered: {
                    const y = sweep.centroid.position.y
                    const dy = y < 28 ? -9 : y > list.height - 28 ? 9 : 0
                    if (!dy) return
                    list.contentY = Math.max(list.originY - list.topMargin,
                        Math.min(list.contentY + dy,list.originY + list.contentHeight + list.bottomMargin - list.height))
                    sweep.extend()
                }
            }
        }
        ActionButton {
            visible: !list.atYEnd && list.remaining > 110
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.margins: 10
            implicitHeight: 34
            text: qsTr("Latest ↓")
            onClicked: list.followNew()
        }
    }
    TypingDots {
        visible:root.compact && !!root.conversation.typingName
        sender:root.conversation.typingName; Layout.leftMargin:root.inset
    }
    RowLayout {
        visible: root.conversation.canSend && root.replyId !== 0
        Layout.leftMargin: root.inset
        Layout.rightMargin: root.inset
        Label { text: qsTr("Reply to"); color: root.theme.accent }
        Label { text: root.replyText; textFormat: Text.PlainText; Layout.fillWidth: true; elide: Text.ElideRight }
        ActionButton { glyph: "close"; kind: "quiet"; hint: qsTr("Cancel reply"); onClicked: root.replyId = 0 }
    }
    RowLayout {
        visible:!!root.editingId; Layout.fillWidth:true; Layout.leftMargin:root.inset; Layout.rightMargin:root.inset
        Glyph { name:"edit"; color:root.theme.accent; size:18 }
        Label { text:qsTr("Editing message"); color:root.theme.accent; Layout.fillWidth:true }
        ActionButton { glyph:"close"; kind:"quiet"; hint:qsTr("Cancel edit"); onClicked:root.cancelEdit() }
    }
    TransferStrip { Layout.fillWidth: true }
    RowLayout {
        visible: root.conversation.canSend && root.hasImage
        Layout.fillWidth: true
        Layout.margins: root.theme.gapSm
        Image { source: root.draftImage; sourceSize.width: 160; Layout.preferredWidth: 96; Layout.preferredHeight: 68; fillMode: Image.PreserveAspectFit }
        Label { Layout.fillWidth: true; text: qsTr("Image ready"); color: root.theme.textMuted }
        ActionButton { glyph: "close"; hint: qsTr("Remove image"); onClicked: root.removeImage() }
    }
    Label {
        Layout.fillWidth: true
        Layout.margins: root.theme.gapLg
        visible: root.conversation.canRead && !root.conversation.canSend
        horizontalAlignment: Text.AlignHCenter
        text: root.conversation.activePeerId ? qsTr("Blocked · Right-click this chat to unblock") : qsTr("Read-only channel · Only the owner and writers can post")
        color: root.theme.textMuted
        wrapMode: Text.Wrap
    }
    Rectangle {
        visible: root.conversation.canSend
        Layout.fillWidth: true
        Layout.margins: root.compact ? 8 : 14
        Layout.topMargin: 10
        Layout.bottomMargin: 10
        Layout.preferredHeight: Math.max(54, scroll.implicitHeight + 12)
        color: root.theme.surface
        border.color: composer.activeFocus ? root.theme.accent : root.theme.border
        radius: root.theme.radius
        z: 3
        Completions {
            id: completions
            catalog: Session.account.emoji || []
            editor: composer
            width: parent.width
            y: -height - root.theme.gapSm
        }
        RowLayout {
            anchors.fill: parent
            anchors.margins: 6
            spacing: 6
            VoiceDraft {
                id:recorded; chat:root.conversation
                visible:chat.recording || !!chat.voicePreview.toString()
                Layout.fillWidth:true
            }
            ActionButton {
                visible:!recorded.visible && !root.editingId
                objectName: "attachButton"
                Layout.alignment: Qt.AlignVCenter
                glyph: "clip"
                kind: "quiet"
                hint: qsTr("Attach file")
                enabled: root.conversation.canSend
                onClicked: {
                    picker.recipient = root.destination
                    picker.open()
                }
            }
            ScrollView {
                ScrollBar.vertical: ChatScrollBar {}
                id: scroll
                visible:!recorded.visible
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                implicitHeight: Math.min(116, Math.ceil(composer.contentHeight) + 10)
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                TextArea {
                    id: composer
                    ContextMenu.menu: EditMenu {
                        objectName:"composerContext"; editor:composer
                        pasteAction:()=>root.pasteClipboard()
                        copyAction:text=>Shell.copyText(Emoji.portable(text))
                    }
                    padding: 5
                    objectName: "composer"
                    textFormat: TextEdit.PlainText
                    persistentSelection: emojis.visible
                    color: root.theme.text
                    placeholderTextColor: root.theme.textDim
                    selectionColor: root.theme.primary
                    selectedTextColor: "white"
                    enabled: root.conversation.canSend
                    placeholderText: qsTr("Write a message…")
                    font.pixelSize: 15
                    wrapMode: TextEdit.Wrap
                    verticalAlignment: TextEdit.AlignVCenter
                    background: null
                    onCursorPositionChanged: if (completions) completions.update()
                    onActiveFocusChanged: if (completions) completions.update()
                    onTextChanged: {
                        if (activeFocus && root.visible) root.conversation.setTyping(text.trim().length > 0)
                        if (completions) completions.update()
                    }
                    Keys.onPressed: event => {
                        if (Emoji.copySelection(event,composer,Shell) || completions.key(event)) return
                        if (event.key===Qt.Key_Escape && root.editingId) { event.accepted=true; root.cancelEdit(); return }
                        if (event.key===Qt.Key_Up && !event.modifiers && !composer.length && !root.editingId && !root.replyId && !root.hasImage) {
                            const last=root.conversation.messages.latestEditable()
                            if(last.id) { root.beginEdit(last); event.accepted=true }
                            return
                        }
                        if (!event.modifiers && (event.key===Qt.Key_PageUp || event.key===Qt.Key_PageDown)) {
                            list.scrollTo(list.contentY + list.height * (event.key===Qt.Key_PageUp ? -0.9 : 0.9))
                            event.accepted=true
                            return
                        }
                        if (event.key === Qt.Key_Period && (event.modifiers & Qt.ControlModifier)) {
                            event.accepted = true
                            emojiButton.openPicker()
                            return
                        }
                        if (event.matches(StandardKey.Paste)) {
                            root.pasteClipboard()
                            event.accepted=true
                            return
                        }
                        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                && !(event.modifiers & Qt.ShiftModifier) && !inputMethodComposing) {
                            event.accepted = true
                            root.send()
                        }
                    }
                }
            }
            ActionButton {
                id: emojiButton
                visible:!recorded.visible
                Layout.alignment: Qt.AlignVCenter
                objectName: root.compact ? "callEmojiToggle" : "emojiToggle"
                glyph: "emoji"
                iconSize: 22
                kind: emojis.visible ? "selected" : "quiet"
                hint: qsTr("Emoji (Ctrl+.)")
                focusPolicy: Qt.NoFocus
                enabled: root.conversation.canSend
                function openPicker() {
                    if (!enabled) return
                    // Moving focus to the popup's search field can clear the editor selection.
                    emojis.first = composer.selectionStart
                    emojis.last = composer.selectionEnd
                    emojis.open()
                }
                onClicked: emojis.visible ? emojis.close() : openPicker()
                onEnabledChanged: if (!enabled && emojis) emojis.close()
                EmojiPicker {
                    id: emojis
                    custom: Session.account.emoji || []
                    property int first
                    property int last
                    width: Math.min(332, Math.max(274, root.width - 2 * (root.inset + 9)))
                    x: parent.width - width + 48
                    y: -height - 16
                    onPicked: symbol => {
                        if (!root.conversation.canSend || !root.visible) return
                        if (first !== last) composer.remove(first, last)
                        composer.insert(first, symbol)
                        composer.cursorPosition = first + symbol.length
                        root.focusInput()
                    }
                }
            }
            ActionButton {
                kind: "primary"
                objectName: "sendOrRecord"
                visible: !root.conversation.voicePreview.toString()
                Layout.alignment: Qt.AlignVCenter
                iconSize: 22
                cornerRadius: 14
                readonly property bool mic: !root.editingId && !root.hasImage && !composer.text.trim() && !root.replyId
                glyph: root.editingId ? "check" : mic ? "mic" : "send"
                hint: root.editingId ? qsTr("Save changes") : mic ? qsTr("Hold to record, release to preview") : qsTr("Send message")
                enabled: root.conversation.canSend && (mic || root.hasImage || composer.text.trim().length > 0)
                onPressed: if (mic) { root.playingId=0; root.conversation.startVoice() }
                onReleased: if (root.conversation.recording) root.conversation.stopVoice()
                onCanceled: if (root.conversation.recording) root.conversation.stopVoice()
                onClicked: if (!mic) root.send()
            }
        }
    }
}
