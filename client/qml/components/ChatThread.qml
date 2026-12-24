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
        onActivated: root.conversation.copyText(root.conversation.messages.selectedText(root.chosen))
    }
    EmojiPicker {
        id: moreReactions
        objectName: "reactionEmojiPicker"
        parent: Overlay.overlay
        anchors.centerIn: parent
        onPicked: symbol => root.react(root.target.id,symbol,root.target.current)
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
                Image { source: Emoji.symbols.get(members.group.emoji) || ""; Layout.preferredWidth: 24; Layout.preferredHeight: 24 }
                Label { text: qsTr("Reactions · %1").arg(members.group.users.length); font.weight: Font.DemiBold; Layout.fillWidth: true }
                ActionButton { kind: "quiet"; glyph: "close"; hint: qsTr("Close"); onClicked: members.close() }
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: members.group.users
                ScrollBar.vertical: ScrollBar {}
                delegate: RowLayout {
                    required property var modelData
                    width: ListView.view.width - 9; height: 43
                    spacing: 10
                    Avatar { size: 32; name: parent.modelData.name; seed: parent.modelData.id }
                    Label { Layout.fillWidth: true; text: parent.modelData.name; textFormat: Text.PlainText; elide: Text.ElideRight }
                }
            }
        }
    }
    AppMenu {
        id: actions
        objectName: "messageActions"
        width: 278
        Item {
            visible: root.canReact
            implicitHeight: visible ? 40 : 0
            implicitWidth: 266
            Row {
                anchors.centerIn: parent
                Repeater {
                    model: ["👍","❤️","😂","🔥","👏","😮","😢","👎"]
                    delegate: Rectangle {
                        required property string modelData
                        width: 33; height: 34; radius: 10
                        color: root.target.current === modelData ? root.theme.accentSoft
                              : hover.hovered ? root.theme.surfaceHover : "transparent"
                        Image {
                            anchors.centerIn: parent
                            source: Emoji.symbols.get(parent.modelData) || ""
                            width: 22; height: 22
                            scale: hover.hovered ? 1.19 : 1
                            Behavior on scale { NumberAnimation { duration: 125; easing.type: Easing.OutCubic } }
                        }
                        HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: { actions.close(); root.react(root.target.id, modelData, root.target.current) } }
                    }
                }
            }
        }
        AppMenuItem { glyph: "emoji";
            visible: root.canReact
            height: visible ? implicitHeight : 0
            text: qsTr("More reactions…")
            onTriggered: moreReactions.open()
        }
        AppMenuItem { glyph: "check";
            text: root.chosen[root.target.id] !== undefined ? qsTr("Deselect") : qsTr("Select")
            onTriggered: root.chosen = root.conversation.messages.selection(root.target.row, root.target.row,
                                                                root.chosen, root.chosen[root.target.id] === undefined)
        }
        AppMenuItem { glyph: "reply";
            visible: root.conversation.canSend
            height: visible ? implicitHeight : 0
            text: qsTr("Reply")
            onTriggered: {
                root.replyId = root.target.id
                root.replyText = root.target.body
                root.focusInput()
            }
        }
        AppMenuItem { glyph: "copy"; text: qsTr("Copy"); onTriggered: root.conversation.copyText(root.target.body) }
        AppMenuItem { glyph: "pin";
            visible: root.conversation.canSend
            height: visible ? implicitHeight : 0
            text: root.target.pinned ? qsTr("Unpin") : qsTr("Pin")
            onTriggered: root.conversation.pinMessage(root.target.id, !root.target.pinned)
        }
        AppMenuItem { glyph: "trash"; destructive: true;
            visible: root.conversation.canSend && !!root.target.mine
            height: visible ? implicitHeight : 0
            text: qsTr("Delete…")
            onTriggered: root.confirmDelete([root.target.id])
        }
    }
    Dialog {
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
        standardButtons: Dialog.Cancel | Dialog.Ok
        onAccepted: {
            for (const id of root.deleting) root.conversation.deleteMessage(Number(id))
            root.chosen = ({})
        }
    }
    property string previous: ""
    property url draftImage
    readonly property bool hasImage: draftImage.toString().length > 0
    readonly property bool reading: visible && !root.conversation.searchAnchor && !!Window.window && Window.window.active
                                    && Window.window.visible && Window.window.visibility !== Window.Minimized
    function updateReader() {
        if (reading) root.conversation.visibleThread = root
        else if (root.conversation.visibleThread === root) root.conversation.visibleThread = null
    }
    onReadingChanged: updateReader()
    Component.onCompleted: updateReader()
    function removeImage() {
        if (hasImage) root.conversation.discardDraft(draftImage)
        draftImage = ""
    }
    Component.onDestruction: {
        if (root.conversation.visibleThread === root) root.conversation.visibleThread = null
        removeImage()
    }
    spacing: 0

    function focusInput() { if (root.conversation.canSend) composer.forceActiveFocus() }
    function send() {
        if (!root.conversation.canSend) return
        if (hasImage) {
            root.conversation.sendFile(draftImage)
            draftImage = ""
            focusInput()
        }
        if (composer.text.trim()) {
            root.conversation.sendText(composer.text, replyId)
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
    }
    onDestinationChanged: {
        if (members) members.close()
        if (moreReactions) moreReactions.close()
        playingId = 0
        replyId = 0
        root.chosen = ({})
        if (actions) actions.close()
        if (confirm) confirm.close()
        if (emojis) emojis.close()
        removeImage()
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
            if (root.playingId === id) root.playingId = 0
            if (root.replyId === id) root.replyId = 0
            const keep = Object.assign({},root.chosen)
            delete keep[id]
            root.chosen = keep
        }
        function onHistoryReady() {
            if (root.conversation.searchAnchor) root.jump(root.conversation.searchAnchor,root.conversation.matchTerm)
            else Qt.callLater(list.positionViewAtEnd)
        }
        function onPinnedHere(id) { root.jump(id,"") }
    }
    Connections {
        target: root.conversation.messages
        property bool follow: true
        function onModelReset() { root.chosen = ({}); root.flashed=0; root.highlight="" }
        function onRowsAboutToBeInserted(parent, first, last) {
            list.animateNew = first === list.count && first === last
            follow = list.atYEnd || list.count === 0 || list.remaining < 90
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
        ActionButton { text: qsTr("Copy"); onClicked: root.conversation.copyText(root.conversation.messages.selectedText(root.chosen)) }
        ActionButton {
            text: qsTr("Delete"); kind: "danger"
            visible: root.conversation.canSend && Object.keys(root.chosen).every(id => root.chosen[id])
            onClicked: root.confirmDelete(Object.keys(root.chosen))
        }
    }
    Rectangle {
        id: pinBar
        objectName: "pinBar"
        readonly property var pin: root.conversation.messages.latestPin
        property var dismissed: 0
        visible: pin.row !== undefined && pin.id !== dismissed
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
            width: parent.width - x - root.inset - 48
            anchors.verticalCenter: parent.verticalCenter
            Label { text: qsTr("Pinned message"); color: root.theme.accent; font.weight: Font.DemiBold; font.pixelSize: 12 }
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
            onClicked: root.jump(pinBar.pin.id,"")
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
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: root.theme.chatBg }
                GradientStop { position: 1; color: root.theme.dark ? "#171e33" : "#e9e8fc" }
            }
        }
        Image {
            anchors.fill: parent
            source: "../theme/ChatPattern.svg"
            fillMode: Image.Tile
            opacity: root.theme.dark ? 0.14 : 0.21
        }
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
                if (moving || sweep.active) return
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
            onHeightChanged: if (remaining < 100 && !moving && !root.flashed && !root.conversation.searchAnchor) Qt.callLater(positionViewAtEnd)
            clip: true
            spacing: root.theme.gapXs
            topMargin: root.inset
            bottomMargin: root.inset
            model: root.conversation.messages
            ScrollBar.vertical: ScrollBar {}
            footer: Item {
                width: list.width
                height: root.conversation.hasNewer ? 54 : 0
                visible: height>0
                ActionButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Load newer messages")
                    kind: "quiet"
                    onClicked: root.conversation.loadNewer()
                }
            }
            header: Item {
                width: list.width
                height: root.conversation.hasMoreMessages ? 54 : 0
                visible: height > 0
                ActionButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Load earlier messages")
                    kind: "quiet"
                    onClicked: root.conversation.loadMore()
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
                    opacity: row.selected ? 0.22 : row.flashing ? 0.24 : 0
                    Behavior on opacity { NumberAnimation { duration: row.flashing ? 110 : 280 } }
                }
                Rectangle {
                    x: 13; width: 23; height: width; radius: width/2
                    anchors.verticalCenter: parent.verticalCenter
                    border.width: 2; border.color: row.selected ? root.theme.primary : root.theme.textDim
                    color: row.selected ? root.theme.primary : root.theme.surface
                    scale: root.selectedCount ? 1 : 0
                    Behavior on scale { NumberAnimation { duration:160; easing.type:Easing.OutBack } }
                    Behavior on color { ColorAnimation { duration:130 } }
                    Glyph {
                        anchors.centerIn: parent; name:"check"; color:"white"; size:16
                        scale:row.selected ? 1 : 0
                        Behavior on scale { NumberAnimation { duration:160; easing.type:Easing.OutBack } }
                    }
                }
                readonly property bool media: imageFile || videoFile
                readonly property bool overlayTime: media && !reactionList.length
                readonly property int gutter: root.selectedCount ? 45 : root.inset
                TapHandler {
                    enabled: !row.model.pending && !row.model.deleted
                    onTapped: (point,button) => {
                        if (root.selectedCount || (point.modifiers & Qt.ControlModifier))
                            root.chosen = root.conversation.messages.selection(row.index,row.index,root.chosen,!row.selected)
                    }
                }
                readonly property bool mine: model.fromMe
                readonly property var reactionList: model.reactions || []
                readonly property bool inlineStamp: !reactionList.length && !attachment && !message.singleEmoji && message.lineCount === 1
                    && message.implicitWidth + stamp.implicitWidth + 10 <= body.width
                readonly property bool attachment: !!model.fileId
                readonly property bool imageFile: attachment && (model.mime || "").startsWith("image/")
                readonly property bool voiceFile: attachment && (model.mime || "").startsWith("audio/")
                readonly property bool videoFile: attachment && !voiceFile && (model.mime || "").startsWith("video/")
                ListView.onPooled: photo.pooled = true
                ListView.onReused: { photo.pooled = false; message.deselect() }
                width: list.width
                height: bubble.height
                MouseArea {
                    z:5; anchors.fill:parent
                    enabled:root.selectedCount>0
                    cursorShape:Qt.PointingHandCursor
                }
                Rectangle {
                    id: bubble
                    x: row.mine ? row.width - root.inset - width : row.gutter
                    width: Math.min(row.width - row.gutter - root.inset, row.width * (root.compact ? 0.90 : 0.74),
                                    Math.max(row.reactionList.length > 1 ? 272 : row.reactionList.length ? 185 : 90, row.attachment ? 300 : message.implicitWidth + (message.singleEmoji || message.text.includes("\n") ? 26 : stamp.implicitWidth + 36),
                                             author.visible ? author.implicitWidth + 32 : 0))
                    height: body.implicitHeight + (row.media ? 0 : root.theme.gap)
                    color: row.mine ? root.theme.bubbleOut : root.theme.bubbleIn
                    border.color: root.theme.dark ? "#232944" : "#ddd9f4"
                    radius: root.theme.bubbleRadius
                    bottomRightRadius: row.mine && !row.media ? root.theme.gapXs : radius
                    bottomLeftRadius: row.mine || row.media ? radius : root.theme.gapXs
                    opacity: row.model.pending ? 0.7 : 1
                    Canvas {
                        visible: !row.media
                        width:10; height:13; y:parent.height-height; x:row.mine ? parent.width-3 : 3-width
                        scale:1
                        transform:Scale { origin.x:5; xScale:row.mine ? 1:-1 }
                        property color fill: bubble.color
                        onFillChanged: requestPaint()
                        onPaint: {
                            const ctx=getContext("2d")
                            ctx.clearRect(0,0,width,height)
                            ctx.fillStyle=fill
                            ctx.beginPath(); ctx.moveTo(0,0); ctx.lineTo(3,0)
                            ctx.quadraticCurveTo(3,10,10,13); ctx.lineTo(0,13); ctx.fill()
                        }
                    }
                    Column {
                        id: body
                        z: 1
                        width: parent.width - (row.media ? 0 : root.theme.gap * 2)
                        anchors.centerIn: parent
                        spacing: row.media ? 0 : 2
                        RowLayout {
                            id: author
                            x: row.media ? 9 : 0
                            visible: !root.conversation.activePeerId && (!row.mine || !!root.conversation.activeSpace.id)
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
                        TextEdit {
                            font.family: Qt.platform.os === "windows" ? "Segoe UI" : Qt.application.font.family
                            id: message
                            visible: !row.attachment
                            width: singleEmoji ? implicitWidth : parent.width
                            anchors.horizontalCenter: parent.horizontalCenter
                            readonly property string raw: row.model.deleted ? qsTr("Message deleted") : row.model.text
                            readonly property string formatted: (row.flashing && root.marked(raw,root.highlight)) || (raw.includes(":") ? Emoji.richMessage(raw,Session.account.emoji) : "")
                            text: formatted || raw
                            font.italic: row.model.deleted
                            textFormat: formatted ? TextEdit.RichText : TextEdit.PlainText
                            selectByMouse: true
                            readOnly: true
                            wrapMode: TextEdit.Wrap
                            color: singleEmoji ? "transparent" : root.theme.text
                            Image {
                                anchors.centerIn: parent
                                width: 34; height: 34
                                source: message.singleEmoji ? Emoji.symbols.get(message.text) : ""
                            }
                            readonly property bool singleEmoji: Emoji.symbols.has(text)
                            font.pixelSize: singleEmoji ? 32 : 15
                        }
                        ChatPhoto {
                            id: photo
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
                                MediaCorners { fill: root.theme.chatBg }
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
                            readonly property bool sharedLine: row.reactionList.length > 0 && parent.width >= 103 + stamp.implicitWidth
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
                                    width: reaction.implicitWidth + 9; height: 26; radius: 13
                                    color: mine ? (root.theme.dark ? "#185987" : "#eefaff")
                                                : (root.theme.dark ? "#20293b" : "#ffffff")
                                    border.color: mine ? (root.theme.dark ? "#72cff8" : "#4594ce") : root.theme.border
                                    Row {
                                        id: reaction
                                        anchors.centerIn: parent
                                        spacing: 3
                                        Image {
                                            width: 21; height: 21
                                            mipmap: true
                                            anchors.verticalCenter: parent.verticalCenter
                                            source: Emoji.symbols.get(chip.modelData.emoji) || ""
                                        }
                                        Row {
                                            spacing: -5
                                            anchors.verticalCenter: parent.verticalCenter
                                            Repeater {
                                                model: chip.modelData.count > 3 ? [] : chip.modelData.users
                                                delegate: Avatar {
                                                    required property var modelData
                                                    size: 22
                                                    seed: modelData.id
                                                    name: modelData.name
                                                    border.color: chip.color
                                                    border.width: 1
                                                }
                                            }
                                        }
                                        Label {
                                            visible: chip.modelData.count > 3
                                            anchors.verticalCenter: parent.verticalCenter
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
                                anchors.bottomMargin: chips.sharedLine ? 6 : row.overlayTime ? (row.videoFile ? 48 : 10) : 0
                                anchors.right: parent.right; anchors.rightMargin: row.media ? 10 : 0
                                anchors.bottom: parent.bottom; spacing:3
                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: row.overlayTime ? "white" : row.mine ? (root.theme.dark ? "#d8e7ff" : root.theme.accent) : root.theme.textDim
                                    font.pixelSize: 11
                                    text: row.model.pending ? qsTr("Sending…") : Qt.formatTime(new Date(Number(row.model.timestamp)), "hh:mm")
                                }
                                Glyph {
                                    visible: row.mine && !row.model.deleted && !row.model.pending
                                    anchors.verticalCenter: parent.verticalCenter
                                    name:row.model.seen ? "receipt" : "check"; size:17
                                    color: row.overlayTime || root.theme.dark ? "#a6e4ff":root.theme.accent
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
                        enabled: !root.selectedCount && !row.model.pending && !row.model.deleted
                        onLongPressed: root.chosen = root.conversation.messages.selection(row.index,row.index,root.chosen,!row.selected)
                        onDoubleTapped: point => {
                            if (!row.media && (!chips.visible || point.position.y<chips.y+body.y))
                                root.react(row.model.messageId,"❤️",row.model.myReaction)
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.RightButton
                        enabled: !row.model.pending && !row.model.deleted
                        onClicked: mouse => {
                            root.target = { id: row.model.messageId, current: row.model.myReaction, row: row.index, body: row.model.text || row.model.fileName,
                                            mine: row.mine, pinned: row.model.pinned }
                            actions.popup(parent, mouse.x, mouse.y)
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
            WheelHandler {
                target: null
                onWheel: event => {
                    const delta = event.pixelDelta.y || event.angleDelta.y * 0.72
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
                visible:!recorded.visible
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
                id: scroll
                visible:!recorded.visible
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                implicitHeight: Math.min(116, Math.ceil(composer.contentHeight) + 10)
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                TextArea {
                    id: composer
                    padding: 5
                    objectName: "composer"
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
                        if (completions.key(event)) return
                        if (event.key === Qt.Key_Period && (event.modifiers & Qt.ControlModifier)) {
                            event.accepted = true
                            emojiButton.openPicker()
                            return
                        }
                        if (event.matches(StandardKey.Paste)) {
                            const image = root.conversation.pasteImage()
                            if (image.toString()) {
                                root.removeImage()
                                root.draftImage = image
                                event.accepted = true
                            }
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
                    allowCustom: true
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
                readonly property bool mic: !root.hasImage && !composer.text.trim() && !root.replyId
                glyph: mic ? "mic" : "send"
                hint: mic ? qsTr("Hold to record, release to preview") : qsTr("Send message")
                enabled: root.conversation.canSend && (mic || root.hasImage || composer.text.trim().length > 0)
                onPressed: if (mic) { root.playingId=0; root.conversation.startVoice() }
                onReleased: if (root.conversation.recording) root.conversation.stopVoice()
                onCanceled: if (root.conversation.recording) root.conversation.stopVoice()
                onClicked: if (!mic) root.send()
            }
        }
    }
}
