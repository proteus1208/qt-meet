import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "components"
import "theme"

RowLayout {
    id: access
    required property var account
    readonly property Theme theme: Theme {}
    spacing: 10
    Label {
        text: qsTr("%1 / min").arg(access.account.rate || 0)
        color: access.theme.textMuted
        font.pixelSize: 12
        ToolTip.visible: rateHover.hovered
        ToolTip.text: qsTr("Requests in the last 60 seconds, excluding media and file chunks")
        HoverHandler { id: rateHover }
    }
    ActionButton {
        implicitHeight: 34
        kind: access.account.restricted ? "selected" : "secondary"
        ink: access.account.restricted ? access.theme.danger : access.theme.text
        text: !access.account.restricted ? qsTr("Access") : access.account.until < 0 ? qsTr("Blocked")
              : qsTr("Until %1").arg(Qt.formatTime(new Date(access.account.until),"hh:mm"))
        onClicked: options.popup(this,0,height + 4)
        AppMenu {
            id: options
            AppMenuItem { glyph: "clock"; text: qsTr("Restrict for 6 hours"); onTriggered: Admin.moderate(access.account.id,6) }
            AppMenuItem { glyph: "block"; destructive: true; text: qsTr("Block indefinitely"); enabled: access.account.until !== -1; onTriggered: Admin.moderate(access.account.id,-1) }
            AppMenuItem { glyph: "check"; text: qsTr("Restore access"); enabled: !!access.account.restricted; onTriggered: Admin.moderate(access.account.id,0) }
        }
    }
}
