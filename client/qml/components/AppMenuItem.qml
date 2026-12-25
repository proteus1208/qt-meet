import QtQuick
import QtQuick.Controls
import "../theme"

MenuItem {
    id: entry
    readonly property Theme theme: Theme {}
    required property string glyph
    property bool destructive: false
    readonly property bool hot: enabled && (highlighted || visualFocus || hovered)
    implicitHeight: visible ? 38 : 0
    leftPadding: 11
    rightPadding: 10
    opacity: enabled ? 1 : 0.46
    hoverEnabled: true
    indicator: null
    PressFeedback { ink:entry.destructive ? entry.theme.danger : entry.theme.accent; radius:8 }
    HoverHandler { enabled: entry.enabled; cursorShape: Qt.PointingHandCursor }
    background: Rectangle {
        color: entry.hot ? (entry.destructive ? entry.theme.dangerSoft : entry.theme.accentSoft) : "transparent"
        radius: 8
        Behavior on color { ColorAnimation { duration: 85 } }
    }
    contentItem: Item {
        Glyph {
            anchors.verticalCenter: parent.verticalCenter
            size: 18
            name: entry.glyph
            color: entry.destructive ? entry.theme.danger : entry.hot ? entry.theme.accent : entry.theme.textMuted
        }
        Text {
            x: 30
            width: Math.max(0,parent.width - x)
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: entry.text
            color: entry.destructive ? entry.theme.danger : entry.hot ? entry.theme.accent : entry.theme.text
            font.pixelSize: 14
            font.family: Qt.platform.os === "windows" ? "Segoe UI" : Qt.application.font.family
            font.weight: Font.Normal
            elide: Text.ElideRight
        }
    }
}
