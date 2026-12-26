import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "components"

SectionPage {
    id: page
    signal chatsRequested()
    signal filesRequested()
    title: qsTr("Transfers")
    subtitle: qsTr("Track or cancel file transfers during this session")
    symbol: "transfer"
    emptyTitle: qsTr("No transfers yet")
    emptyBody: qsTr("Use the paperclip in a chat to send a file, or choose Download in Files. Return here to check progress, see where a file was saved, or cancel a transfer.")
    model: Chat.transfers
    emptyActions: [
        ActionButton { glyph:"chat"; text:qsTr("Open chats"); onClicked:page.chatsRequested() },
        ActionButton { glyph:"folder"; kind:"primary"; text:qsTr("Browse files"); onClicked:page.filesRequested() }
    ]
    actions: ActionButton { hint:qsTr("Remove finished entries from this list. Saved files are kept."); text: qsTr("Clear finished"); enabled: page.count > 0; onClicked: Chat.clearFinished() }
    delegate: Rectangle {
        id: row
        required property var model
        readonly property bool running: model.state < 2
        width: ListView.view.width
        height: 86
        radius: 12
        color: page.theme.surface
        RowLayout {
            anchors.fill: parent
            anchors.margins: page.theme.gapLg
            spacing: 14
            Glyph { name: "download"; rotation: row.model.isUpload ? 180 : 0; color: page.theme.accent; size: 23 }
            ColumnLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: (row.model.isUpload ? qsTr("Upload · "):qsTr("Download · "))+row.model.name
                    elide: Text.ElideMiddle
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    color: page.theme.textMuted
                    font.pixelSize: 12
                    text: row.model.localPath || (row.running ? page.theme.formatBytes(row.model.done) + " / " : "")
                          + page.theme.formatBytes(row.model.total)
                }
                Rectangle {
                    visible: row.running
                    Layout.fillWidth: true
                    Layout.preferredHeight: 4
                    radius: 2
                    color: page.theme.border
                    Rectangle { width: parent.width * row.model.progress; height: 4; radius: 2; color: page.theme.accent }
                }
            }
            Label {
                color: row.model.state === 3 ? page.theme.danger : row.model.state === 2 ? page.theme.success : page.theme.textMuted
                text: [qsTr("Preparing"), row.model.isUpload ? qsTr("Uploading") : qsTr("Downloading"),
                       qsTr("Complete"), qsTr("Failed"), qsTr("Cancelled")][row.model.state]
                      + (row.model.state === 1 && row.model.total ? "  " + Math.floor(row.model.progress * 100) + "%" : "")
            }
            ActionButton {
                visible: row.running
                glyph: "close"
                hint: qsTr("Cancel transfer")
                onClicked: Chat.cancelTransfer(row.model.transferId)
            }
        }
    }
}
