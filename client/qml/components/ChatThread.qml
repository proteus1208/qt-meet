import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtMeet
import "../theme"

ColumnLayout {
    id: root
    property bool compact: false
    readonly property Theme theme: Theme {}
    readonly property int inset: compact ? 12 : 22
    readonly property string destination: Chat.activePeerId ? "p" + Chat.activePeerId : "c" + Chat.activeConversationId
    property var drafts: ({})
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
            Chat.sendText(composer.text)
            composer.clear()
            focusInput()
            Qt.callLater(list.positionViewAtEnd)
        }
    }
    onDestinationChanged: {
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
        Rectangle { anchors.fill: parent; color: root.theme.chatBg }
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
            spacing: 6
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
                                    Math.max(90, row.attachment ? 300 : message.implicitWidth + 28,
                                             author.visible ? author.implicitWidth + 32 : 0))
                    height: body.implicitHeight + 15
                    color: row.mine ? root.theme.bubbleOut : root.theme.bubbleIn
                    radius: 16
                    bottomRightRadius: row.mine ? 4 : 16
                    bottomLeftRadius: row.mine ? 16 : 4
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
                        TextEdit {
                            font.family: Qt.platform.os === "windows" ? "Segoe UI" : Qt.application.font.family
                            id: message
                            visible: !row.attachment
                            width: parent.width
                            text: row.model.text
                            textFormat: TextEdit.PlainText
                            selectByMouse: true
                            readOnly: true
                            wrapMode: TextEdit.Wrap
                            color: root.theme.text
                            font.pixelSize: 15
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
                        Label {
                            width: parent.width
                            horizontalAlignment: Text.AlignRight
                            color: row.mine && root.theme.dark ? "#e0ddff" : root.theme.textMuted
                            font.pixelSize: 11
                            text: row.model.pending ? qsTr("Sending…") : Qt.formatTime(new Date(Number(row.model.timestamp)), "hh:mm") + (row.mine ? "  ✓" : "")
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
        radius: 17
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
                    enabled: Chat.canSend
                    placeholderText: qsTr("Write a message…")
                    font.pixelSize: 15
                    wrapMode: TextEdit.Wrap
                    verticalAlignment: TextEdit.AlignVCenter
                    background: null
                    Keys.onPressed: event => {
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
                kind: "primary"
                glyph: "send"
                hint: qsTr("Send message")
                enabled: Chat.canSend && (root.hasImage || composer.text.trim().length > 0)
                onClicked: root.send()
            }
        }
    }
}
