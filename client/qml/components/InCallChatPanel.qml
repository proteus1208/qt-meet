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
    property real preferredWidth: 0
    readonly property real maxWidth: Math.max(264, parent.width - 240)
    readonly property real widthHint: open && visible ? Math.min(maxWidth,preferredWidth || Math.min(368,Math.max(300,parent.width*0.39))) : 0
    anchors.right: parent.right
    anchors.top: parent.top
    anchors.bottom: parent.bottom
    anchors.bottomMargin: 74
    width: widthHint
    visible: open
    color: theme.surface
    radius: 0
    objectName: "sessionChatPanel"
    PaneHandle {
        objectName: "sessionChatHandle"
        anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom
        width: 1; reverse: true; paneWidth: panel.width
        onResized: value => panel.preferredWidth=Math.max(264,Math.min(panel.maxWidth,value))
        onReset: panel.preferredWidth=0
    }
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
            text: qsTr("Cleared when the last participant leaves")
            color: panel.theme.textMuted
            font.pixelSize: 13
            Layout.leftMargin: 14
        }
        ChatThread { conversation: panel.conversation; id: thread; compact: true; Layout.fillWidth: true; Layout.fillHeight: true }
    }
}
