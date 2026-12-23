import QtQuick
import QtQuick.Controls
import "../theme"

Slider {
    id: control
    readonly property Theme theme: Theme {}
    implicitHeight: 34
    implicitWidth: 180
    padding: 5
    opacity: enabled ? 1 : 0.5
    HoverHandler { enabled: control.enabled; cursorShape: Qt.PointingHandCursor }
    background: Rectangle {
        x: control.leftPadding + control.handle.width / 2
        y: (control.height - height) / 2
        width: control.availableWidth - control.handle.width
        height: 6
        radius: 3
        color: control.theme.border
        Rectangle {
            x: control.mirrored ? parent.width - width : 0
            width: control.position * parent.width
            height: parent.height
            radius: parent.radius
            color: control.theme.accent
        }
    }
    handle: Rectangle {
        implicitWidth: 18
        implicitHeight: 18
        x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
        y: (control.height - height) / 2
        radius: width / 2
        color: control.theme.accent
        border.color: control.theme.surface
        border.width: 2
        scale: control.pressed ? 1.18 : 1
        Behavior on scale { NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }
        Rectangle {
            anchors.fill: parent
            anchors.margins: -5
            radius: width / 2
            color: parent.color
            opacity: control.pressed ? 0.28 : control.visualFocus || control.hovered ? 0.18 : 0
            Behavior on opacity { NumberAnimation { duration: 110 } }
        }
    }
}
