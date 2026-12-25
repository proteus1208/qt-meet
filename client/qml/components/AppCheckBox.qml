import QtQuick
import QtQuick.Controls
import "../theme"

CheckBox {
    id: control
    readonly property Theme theme: Theme {}
    readonly property bool marked: checkState !== Qt.Unchecked
    spacing: 9
    padding: 0
    implicitHeight: Math.max(32, implicitContentHeight + 6)
    implicitWidth: text ? implicitContentWidth : 32
    opacity: enabled ? 1 : 0.5
    indicator: Rectangle {
        x: control.text ? 1 : Math.round((control.width-width)/2)
        y: Math.round((control.height-height)/2)
        width: 19; height: 19; radius: 6
        color: control.marked ? control.theme.primary : control.hovered ? control.theme.surfaceHover : control.theme.surface
        border.color: control.hovered || control.visualFocus ? control.theme.accent :
                      control.marked ? control.theme.primary : control.theme.textDim
        border.width: control.visualFocus ? 2 : 1
        scale: control.down ? 0.87 : 1
        Behavior on scale { NumberAnimation { duration: 90 } }
        Behavior on color { ColorAnimation { duration: 140 } }
        Item {
            anchors.fill: parent
            scale: control.marked ? 1 : 0
            Behavior on scale { NumberAnimation { duration: 135; easing.type: Easing.OutCubic } }
            Glyph { visible: control.checked && control.checkState===Qt.Checked; name: "check"; size: 15; color: "white"; anchors.centerIn: parent }
            Rectangle { visible: control.checkState===Qt.PartiallyChecked; anchors.centerIn: parent; width: 10; height: 2; radius: 1; color: "white" }
        }
    }
    contentItem: Label {
        leftPadding: control.indicator.width + control.spacing
        text: control.text
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: control.theme.text
        font: control.font
        verticalAlignment: Text.AlignVCenter
    }
    HoverHandler { enabled: control.enabled; cursorShape: Qt.PointingHandCursor }
}
