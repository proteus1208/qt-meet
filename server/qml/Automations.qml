import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "components"
import "theme"

ColumnLayout {
    id: root
    readonly property Theme theme: Theme {}
    spacing: theme.gapLg
    enabled: Admin.running
    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: Admin.running ? qsTr("Integration bots · Local HTTP API  /api/v1") : qsTr("Start the service to manage integrations.")
        font.pixelSize: 18
        font.bold: true
    }
    Label {
        Layout.fillWidth: true
        text: qsTr("Bots request membership through the API. Owners approve requests and choose who can post. The activity column counts API requests over the last 60 seconds.")
        color: root.theme.textMuted
        wrapMode: Text.Wrap
    }
    function issue(id) {
        const value = Admin.issueBotKey(botName.text,id)
        if (!value) return
        botName.clear()
        key.text=value
        secret.open()
    }
    RowLayout {
        Layout.fillWidth: true
        Field {
            id: botName
            placeholderText: qsTr("Bot name")
            Layout.fillWidth: true
            maximumLength: 64
        }
        ActionButton {
            text: qsTr("Create bot")
            glyph: "plus"
            kind: "primary"
            enabled: !!botName.text.trim()
            onClicked: root.issue(0)
        }
    }
    ListView {
        id: bots
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 8
        clip: true
        model: Admin.bots
        ScrollBar.vertical: ChatScrollBar {}
        Label { visible: !bots.count; anchors.centerIn: parent; text: qsTr("No bots yet"); color: root.theme.textMuted }
        delegate: Rectangle {
            id: row
            required property var modelData
            width: bots.width
            height: 66
            radius: root.theme.radiusSm
            color: root.theme.surface
            RowLayout {
                anchors.fill: parent; anchors.margins: 12; spacing: 12
                Glyph { name: "bolt"; size: 22; color: root.theme.accent }
                Label {
                    Layout.fillWidth: true
                    text: row.modelData.name
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    font.bold: true
                }
                AccountAccess { account: row.modelData }
                ActionButton {
                    implicitHeight: 34; text: qsTr("Rotate key")
                    onClicked: { rotate.botId = row.modelData.id; rotate.open() }
                }
            }
        }
    }
    AppDialog {
        id: rotate
        width: 390
        property var botId
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Replace this bot’s key?")
        confirmLabel:qsTr("Replace key"); destructive:true
        contentItem: Label { text: qsTr("The current key will stop working immediately.") }
        onAccepted: root.issue(botId)
    }
    AppDialog {
        id: secret
        parent: Overlay.overlay
        width: Math.min(650,parent.width-64)
        anchors.centerIn: parent
        title: qsTr("Copy the key now. It will only be shown once.")
        modal: true
        closeOnly:true
        contentItem: RowLayout {
            Field { id: key; readOnly: true; Layout.fillWidth: true; selectByMouse: true }
            ActionButton { text: qsTr("Copy"); onClicked: { key.selectAll(); key.copy() } }
        }
        onClosed: key.clear()
        Connections { target: Admin; function onRunningChanged() { if (!Admin.running) secret.close() } }
    }
}
