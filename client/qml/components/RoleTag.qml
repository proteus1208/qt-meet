import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "../theme"
import "Emoji.js" as Emoji

Label {
    id: role
    property string value: ""
    readonly property Theme theme: Theme {}
    visible: !!value
    text: value
    textFormat: Text.PlainText
    font.pixelSize: 12
    font.weight: Font.DemiBold
    Layout.maximumWidth: 110
    Layout.minimumWidth: 0
    elide: Text.ElideRight
    color: theme.accent
    leftPadding: 7; rightPadding: 7; topPadding: 2; bottomPadding: 2
    background: Rectangle { radius: 6; color: role.theme.accentSoft }
    function copyRole() { Shell.copyText(Emoji.portable(value)); copied.restart() }
    Timer { id: copied; interval: 1100 }
    ToolTip.visible: hover.hovered || copied.running
    ToolTip.text: copied.running ? qsTr("Copied") : value + " · " + qsTr("Right-click to copy")
    HoverHandler { id: hover }
    TapHandler { acceptedButtons: Qt.RightButton; onTapped: role.copyRole() }
}
