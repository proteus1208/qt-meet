import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "../theme"

Rectangle {
    id: panel
    required property var sessionCall
    required property var conversation
    property bool open: false
    property string title
    readonly property Theme theme: Theme {}
    readonly property real widthHint: open ? Math.min(368, Math.max(310, parent.width * 0.39)) : 0
    anchors.right: parent.right
    anchors.top: parent.top
    anchors.bottom: parent.bottom
    anchors.bottomMargin: 95
    width: widthHint
    visible: open
    color: theme.surface
    radius: 14
    onOpenChanged: if (open) thread.focusInput()
    ColumnLayout {
        anchors.fill: parent
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: panel.theme.gap
            Label {
                Layout.fillWidth: true
                text: panel.title
                textFormat: Text.PlainText
                font.pixelSize: 17
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            ActionButton { glyph: "close"; kind: "quiet"; hint: qsTr("Close chat"); onClicked: panel.open = false }
        }
        Label {
            visible: panel.sessionCall.state === 4
            text: qsTr("Visible to everyone in this meeting")
            color: panel.theme.textMuted
            font.pixelSize: 13
            Layout.leftMargin: 14
        }
        ChatThread { conversation: panel.conversation; id: thread; compact: true; Layout.fillWidth: true; Layout.fillHeight: true }
    }
}
