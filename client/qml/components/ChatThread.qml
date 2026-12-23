import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtMeet
import "../theme"
import "Emoji.js" as Emoji

ColumnLayout {
    id: root
    property bool compact: false
    readonly property Theme theme: Theme {}
    readonly property int inset: compact ? 12 : 22
    readonly property string destination: Chat.activePeerId ? "p" + Chat.activePeerId : "c" + Chat.activeConversationId
    property var drafts: ({})
    property int replyId: 0
    property string replyText
    property var target: ({})
    Menu {
        id: actions
        objectName: "messageActions"
        width: 176
        padding: 5
        background: Rectangle { color: root.theme.surface; border.color: root.theme.border; radius: root.theme.radius }
        MenuItem {
            text: qsTr("Reply")
            onTriggered: {
                root.replyId = root.target.id
                root.replyText = root.target.body
                root.focusInput()
            }
        }
        MenuItem { text: qsTr("Copy"); onTriggered: Chat.copyText(root.target.body) }
        MenuItem {
            text: root.target.pinned ? qsTr("Unpin") : qsTr("Pin")
            onTriggered: Chat.pinMessage(root.target.id, !root.target.pinned)
        }
        MenuItem {
            visible: !!root.target.mine
            height: visible ? implicitHeight : 0
            text: qsTr("Delete…")
            onTriggered: confirm.open()
        }
    }
    Dialog {
        id: confirm
        anchors.centerIn: Overlay.overlay
        title: qsTr("Delete for everyone?")
        modal: true
        standardButtons: Dialog.Cancel | Dialog.Ok
        onAccepted: Chat.deleteMessage(root.target.id)
    }
    property string previous: ""
    property url draftImage
    readonly property bool hasImage: draftImage.toString().length > 0
    readonly property bool reading: visible && !!Window.window && Window.window.active
                                    && Window.window.visible && Window.window.visibility !== Window.Minimized
    function updateReader() {
        if (reading) Chat.visibleThread = root
        else if (Chat.visibleThread === root) Chat.visibleThread = null
    }
    onReadingChanged: updateReader()
    Component.onCompleted: updateReader()
    function removeImage() {
        if (hasImage) Chat.discardDraft(draftImage)
        draftImage = ""
    }
    Component.onDestruction: {
        if (Chat.visibleThread === root) Chat.visibleThread = null
        removeImage()
    }
    spacing: 0

    function focusInput() { composer.forceActiveFocus() }
    function send() {
        if (!Chat.canSend) return
        if (hasImage) {
            Chat.sendFile(draftImage)
            draftImage = ""
            focusInput()
        }
        if (composer.text.trim()) {
            Chat.sendText(composer.text, replyId)
            replyId = 0
            composer.clear()
            focusInput()
            Qt.callLater(list.positionViewAtEnd)
        }
    }
    onVisibleChanged: if (!visible && emojis) emojis.close()
    onDestinationChanged: {
        replyId = 0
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
                Chat.sendFile(selectedFile)
        }
    }
    Connections {
        target: Chat
        function onMessageDeleted(id) { if (root.replyId === id) root.replyId = 0 }
        function onHistoryReady() { Qt.callLater(list.positionViewAtEnd) }
    }
    Connections {
        target: Chat.messages
        property bool follow: true
        function onRowsAboutToBeInserted(parent, first, last) {
            follow = list.atYEnd || list.count === 0 || list.remaining < 90
        }
        function onRowsInserted(parent, first, last) {
            // Leave the viewport anchored when earlier history is prepended.
            if (follow && (last === list.count - 1 || first > 0))
                Qt.callLater(list.positionViewAtEnd)
        }
    }
    Item {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: root.theme.chatBg }
                GradientStop { position: 1; color: root.theme.dark ? "#171e33" : "#c5ded9" }
            }
        }
        Image {
            anchors.fill: parent
            source: "../theme/ChatPattern.svg"
            fillMode: Image.Tile
            opacity: root.theme.dark ? 0.14 : 0.26
        }
        ListView {
            id: list
            objectName: "messageList"
            anchors.fill: parent
            reuseItems: true
            cacheBuffer: 300
            readonly property real remaining: contentHeight + bottomMargin - (contentY - originY) - height
            onHeightChanged: if (remaining < 100 && !moving) Qt.callLater(positionViewAtEnd)
            clip: true
            spacing: root.theme.gapXs
            topMargin: root.inset
            bottomMargin: root.inset
            model: Chat.messages
            ScrollBar.vertical: ScrollBar {}
            header: Item {
                width: list.width
                height: Chat.hasMoreMessages ? 54 : 0
                visible: height > 0
                ActionButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Load earlier messages")
                    kind: "quiet"
                    onClicked: Chat.loadMore()
                }
            }
            delegate: Item {
                id: row
                required property var model
                readonly property bool mine: model.fromMe
                readonly property bool inlineStamp: !attachment && !message.singleEmoji && message.lineCount === 1
                    && message.implicitWidth + stamp.implicitWidth + 10 <= body.width
                readonly property bool attachment: !!model.fileId
                readonly property bool imageFile: attachment && model.mime.startsWith("image/")
                readonly property bool videoFile: attachment && model.mime.startsWith("video/")
                ListView.onPooled: photo.pooled = true
                ListView.onReused: { photo.pooled = false; message.deselect() }
                width: list.width
                height: bubble.height
                Rectangle {
                    id: bubble
                    x: row.mine ? row.width - root.inset - width : root.inset
                    width: Math.min(row.width * (root.compact ? 0.90 : 0.74),
                                    Math.max(90, row.attachment ? 300 : message.implicitWidth + (message.singleEmoji || message.text.includes("\n") ? 26 : stamp.implicitWidth + 36),
                                             author.visible ? author.implicitWidth + 32 : 0))
                    height: body.implicitHeight + 12
                    color: row.mine ? root.theme.bubbleOut : root.theme.bubbleIn
                    radius: 13
                    bottomRightRadius: row.mine ? 4 : 13
                    bottomLeftRadius: row.mine ? 13 : 4
                    opacity: row.model.pending ? 0.7 : 1
                    Column {
                        id: body
                        width: parent.width - 24
                        anchors.centerIn: parent
                        spacing: 2
                        Label {
                            id: author
                            visible: !row.mine && !Chat.activePeerId
                            text: visible ? Chat.nameForUser(row.model.fromUserId) : ""
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            textFormat: Text.PlainText
                            color: root.theme.accent
                            width: parent.width
                            elide: Text.ElideRight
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
                            text: row.model.deleted ? qsTr("Message deleted") : row.model.text
                            font.italic: row.model.deleted
                            textFormat: TextEdit.PlainText
                            selectByMouse: true
                            readOnly: true
                            wrapMode: TextEdit.Wrap
                            color: root.theme.text
                            readonly property bool singleEmoji: Emoji.symbols.has(text)
                            font.pixelSize: singleEmoji ? 32 : 15
                        }
                        ChatPhoto {
                            id: photo
                            visible: row.imageFile
                            fileId: row.imageFile ? row.model.fileId : ""
                            width: parent.width
                            height: Math.min(300, Math.max(85, width * ratio))
                        }
                        RowLayout {
                            visible: row.attachment
                            width: parent.width
                            spacing: 9
                            Glyph { name: "file"; size: 23; visible: !row.imageFile && !row.videoFile; color: root.theme.text }
                            ActionButton {
                                visible: row.videoFile && !root.compact
                                glyph: "play"; hint: qsTr("Play video")
                                onClicked: Explorer.openMedia(Chat.attachmentUrl(row.model.fileId), row.model.fileName)
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    Layout.fillWidth: true
                                    text: row.model.fileName
                                    textFormat: Text.PlainText
                                    elide: Text.ElideMiddle
                                    font.weight: Font.DemiBold
                                }
                                Label { text: root.theme.formatBytes(row.model.fileSize); font.pixelSize: 12 }
                            }
                            ActionButton {
                                glyph: "download"
                                hint: qsTr("Save to Downloads")
                                implicitHeight: 35
                                onClicked: Chat.downloadAttachment(row.model.fileId, row.model.fileName)
                            }
                        }
                        Item {
                            width: parent.width
                            height: row.inlineStamp ? 1 : stamp.implicitHeight
                            Label {
                                id: stamp
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                color: row.mine ? (root.theme.dark ? "#d8e7ff" : root.theme.success) : root.theme.textDim
                                font.pixelSize: 11
                                text: row.model.pending ? qsTr("Sending…") : Qt.formatTime(new Date(Number(row.model.timestamp)), "hh:mm")
                                    + (row.mine && !row.model.deleted ? (row.model.seen ? "  ✓✓" : "  ✓") : "")
                            }
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.RightButton
                        enabled: !row.model.pending && !row.model.deleted
                        onClicked: mouse => {
                            root.target = { id: row.model.messageId, body: row.model.text || row.model.fileName,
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
        ActionButton {
            visible: !list.atYEnd && list.remaining > 110
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.margins: 10
            implicitHeight: 34
            text: qsTr("Latest ↓")
            onClicked: list.positionViewAtEnd()
        }
    }
    Label {
        visible: !!Chat.typingName
        text: qsTr("%1 is typing…").arg(Chat.typingName)
        textFormat: Text.PlainText
        Layout.leftMargin: root.inset
        Layout.fillWidth: true
        elide: Text.ElideRight
        color: root.theme.accent
        font.pixelSize: 13
    }
    RowLayout {
        visible: root.replyId !== 0
        Layout.leftMargin: root.inset
        Layout.rightMargin: root.inset
        Label { text: qsTr("Reply to"); color: root.theme.accent }
        Label { text: root.replyText; textFormat: Text.PlainText; Layout.fillWidth: true; elide: Text.ElideRight }
        ActionButton { glyph: "close"; kind: "quiet"; hint: qsTr("Cancel reply"); onClicked: root.replyId = 0 }
    }
    TransferStrip { Layout.fillWidth: true }
    RowLayout {
        visible: root.hasImage
        Layout.fillWidth: true
        Layout.margins: 8
        Image { source: root.draftImage; sourceSize.width: 160; Layout.preferredWidth: 96; Layout.preferredHeight: 68; fillMode: Image.PreserveAspectFit }
        Label { Layout.fillWidth: true; text: qsTr("Image ready"); color: root.theme.textMuted }
        ActionButton { glyph: "close"; hint: qsTr("Remove image"); onClicked: root.removeImage() }
    }
    Rectangle {
        Layout.fillWidth: true
        Layout.margins: root.inset
        Layout.topMargin: 12
        Layout.preferredHeight: Math.max(60, scroll.implicitHeight + 16)
        color: root.theme.surfaceAlt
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
            anchors.margins: 9
            spacing: 6
            ActionButton {
                glyph: "clip"
                kind: "quiet"
                hint: qsTr("Attach file")
                enabled: Chat.canSend
                onClicked: {
                    picker.recipient = root.destination
                    picker.open()
                }
            }
            ScrollView {
                id: scroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                implicitHeight: Math.min(116, composer.implicitHeight)
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                TextArea {
                    id: composer
                    objectName: "composer"
                    persistentSelection: emojis.visible
                    color: root.theme.text
                    placeholderTextColor: root.theme.textDim
                    selectionColor: root.theme.primary
                    selectedTextColor: "white"
                    enabled: Chat.canSend
                    placeholderText: qsTr("Write a message…")
                    font.pixelSize: 15
                    wrapMode: TextEdit.Wrap
                    verticalAlignment: TextEdit.AlignVCenter
                    background: null
                    onCursorPositionChanged: if (completions) completions.update()
                    onActiveFocusChanged: if (completions) completions.update()
                    onTextChanged: {
                        if (activeFocus && root.visible) Chat.setTyping(text.trim().length > 0)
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
                            const image = Chat.pasteImage()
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
                objectName: root.compact ? "callEmojiToggle" : "emojiToggle"
                glyph: "emoji"
                iconSize: 22
                kind: emojis.visible ? "selected" : "quiet"
                hint: qsTr("Emoji (Ctrl+.)")
                focusPolicy: Qt.NoFocus
                enabled: Chat.canSend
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
                    property int first
                    property int last
                    width: Math.min(332, Math.max(274, root.width - 2 * (root.inset + 9)))
                    x: parent.width - width + 48
                    y: -height - 16
                    onPicked: symbol => {
                        if (!Chat.canSend || !root.visible) return
                        if (first !== last) composer.remove(first, last)
                        composer.insert(first, symbol)
                        composer.cursorPosition = first + symbol.length
                        root.focusInput()
                    }
                }
            }
            ActionButton {
                kind: "primary"
                glyph: "send"
                hint: qsTr("Send message")
                enabled: Chat.canSend && (root.hasImage || composer.text.trim().length > 0)
                onClicked: root.send()
            }
        }
    }
}
