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
    spacing: 0

    function focusInput() { composer.forceActiveFocus() }
    function send() {
        if (Chat.canSend && composer.text.trim()) {
            Chat.sendText(composer.text)
            composer.clear()
            focusInput()
            Qt.callLater(list.positionViewAtEnd)
        }
    }
    onDestinationChanged: {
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
        function onRowsInserted(parent, first, last) {
            // Leave the viewport anchored when earlier history is prepended.
            if (last === list.count - 1 || first > 0)
                Qt.callLater(list.positionViewAtEnd)
        }
    }
    ListView {
        id: list
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 14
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
            width: list.width
            height: bubble.height
            Rectangle {
                id: bubble
                x: row.mine ? row.width - root.inset - width : root.inset
                width: Math.min(row.width * (root.compact ? 0.90 : 0.74),
                                Math.max(90, row.attachment ? 280 : message.implicitWidth + 32,
                                         author.visible ? author.implicitWidth + 32 : 0))
                height: body.implicitHeight + 20
                color: row.mine ? root.theme.bubbleOut : root.theme.bubbleIn
                radius: 16
                bottomRightRadius: row.mine ? 4 : 16
                bottomLeftRadius: row.mine ? 16 : 4
                opacity: row.model.pending ? 0.7 : 1
                Column {
                    id: body
                    width: parent.width - 28
                    anchors.centerIn: parent
                    spacing: 4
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
                    RowLayout {
                        visible: row.attachment
                        width: parent.width
                        spacing: 9
                        Glyph { name: "file"; size: 23 }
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
                        color: row.mine ? "#e0ddff" : root.theme.textMuted
                        font.pixelSize: 11
                        text: row.model.pending ? qsTr("Sending…") : Qt.formatTime(new Date(Number(row.model.timestamp)), "hh:mm")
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
    Rectangle {
        Layout.fillWidth: true
        Layout.margins: root.inset
        Layout.topMargin: 4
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
                    enabled: Chat.canSend
                    placeholderText: qsTr("Write a message…")
                    font.pixelSize: 15
                    wrapMode: TextEdit.Wrap
                    verticalAlignment: TextEdit.AlignVCenter
                    background: null
                    Keys.onPressed: event => {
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
                enabled: Chat.canSend && composer.text.trim().length > 0
                onClicked: root.send()
            }
        }
    }
}
