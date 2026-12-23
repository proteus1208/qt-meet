import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "components"

SectionPage {
    id: page
    title: qsTr("Live channels")
    subtitle: qsTr("Server broadcasts   ·   %1").arg(Session.transportModeLabel)
    symbol: "live"
    emptyTitle: qsTr("No channels available")
    emptyBody: qsTr("Camera and screen broadcasts will appear here when the server publishes them.")
    model: Call.channels
    actions: ActionButton { text: qsTr("Refresh"); glyph: "refresh"; onClicked: Call.refreshChannels() }
    delegate: Rectangle {
        id: row
        required property var modelData
        width: ListView.view.width
        height: 94
        color: page.theme.surface
        radius: 12
        RowLayout {
            anchors.fill: parent
            anchors.margins: 20
            spacing: 16
            Glyph { name: "live"; size: 28; color: row.modelData.running ? page.theme.success : page.theme.textDim }
            ColumnLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: row.modelData.name
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("%1 viewers   ·   %2 kbps   ·   %3   %4").arg(row.modelData.viewers)
                        .arg(row.modelData.bitrateKbps).arg(row.modelData.videoLabel).arg(row.modelData.audioLabel)
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: page.theme.textMuted
                }
            }
            ActionButton {
                kind: "primary"
                glyph: "play"
                text: row.modelData.running ? qsTr("Watch") : qsTr("Offline")
                enabled: !Call.joining && row.modelData.running && Call.state === 0
                onClicked: Call.joinChannel(row.modelData.id)
            }
        }
    }
}
