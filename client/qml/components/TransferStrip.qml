import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "../theme"

Rectangle {
    id: bar
    readonly property Theme theme: Theme {}
    readonly property var transfer: Chat.transfers.latest
    readonly property bool running: transfer.state <= 1
    property string dismissed
    visible: !!transfer.transferId && (running || dismiss.running) && transfer.transferId !== dismissed
    implicitHeight: 48
    color: theme.surface
    onTransferChanged: if (transfer.transferId && !running) dismiss.restart()
    Timer { id: dismiss; interval: 5000 }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 8
        spacing: 10
        Glyph { name: "transfer"; color: bar.theme.accent }
        Label {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: (bar.transfer.isUpload ? qsTr("Upload") : qsTr("Download")) + "  ·  " + (bar.transfer.name || "")
            elide: Text.ElideMiddle
        }
        Label {
            font.pixelSize: 12
            color: bar.transfer.state === 3 ? bar.theme.danger : bar.theme.accent
            text: [qsTr("Preparing…"), bar.transfer.total ? Math.floor(bar.transfer.progress * 100) + "%" : qsTr("Starting…"),
                   qsTr("Complete"), qsTr("Failed"), qsTr("Cancelled")][bar.transfer.state] || ""
        }
        ActionButton {
            kind: "quiet"
            glyph: "close"
            implicitHeight: 32
            hint: bar.running ? qsTr("Cancel transfer") : qsTr("Dismiss")
            onClicked: {
                if (bar.running) Chat.cancelTransfer(bar.transfer.transferId)
                else bar.dismissed = bar.transfer.transferId
            }
        }
    }
    Rectangle {
        anchors.bottom: parent.bottom
        height: 3
        width: bar.width * Math.min(1, bar.transfer.progress || 0)
        color: bar.theme.accent
    }
}
