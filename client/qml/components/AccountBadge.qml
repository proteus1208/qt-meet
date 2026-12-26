import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "../theme"
import "Emoji.js" as Emoji

RowLayout {
    id: badge
    required property var userId
    readonly property var entry: Session.account.badges?.[String(userId)]
    readonly property Theme theme: Theme {}
    property bool news: false
    visible: !!entry || news
    Label {
        visible:badge.news || !!badge.entry?.authority
        text:badge.news ? qsTr("Official") : (badge.entry?.authority || "")
        font.pixelSize:11; font.weight:Font.DemiBold
        color:badge.theme.dark ? "#84dcff" : "#075f8b"
        leftPadding:7; rightPadding:7; topPadding:2; bottomPadding:2
        background:Rectangle { radius:6; color:badge.theme.dark?"#193f59":"#d6f0ff" }
    }
    spacing: 4
    RoleTag { objectName: "roleTag-"+badge.userId; value: badge.entry?.role || "" }
    Image {
        visible: !!badge.entry?.badge
        sourceSize: Qt.size(18, 18)
        source: Emoji.symbols.get(badge.entry?.badge) || ""
        Layout.preferredWidth: 18; Layout.preferredHeight: 18
    }
    Label {
        visible: !!badge.entry?.premium && !badge.entry.badge
        text: "✦"; color: badge.theme.accent; font.pixelSize: 17
    }
    Label {
        visible: !!text
        text: badge.entry?.tag || ""
        textFormat: Text.PlainText
        font.pixelSize: 11; font.weight: Font.DemiBold
        Layout.maximumWidth: 88
        elide: Text.ElideRight
        color: badge.theme.accent
        leftPadding: 6; rightPadding: 6; topPadding: 2; bottomPadding: 2
        background: Rectangle { radius: 6; color: badge.theme.accentSoft }
        ToolTip.visible: hover.hovered
        ToolTip.text: text
        HoverHandler { id: hover }
    }
}
