import QtQuick
import QtQuick.Controls
import "../theme"

Switch {
    id: control
    readonly property Theme theme: Theme {}
    spacing: control.theme.gap
    padding: 0
    implicitHeight: 36
    implicitWidth: Math.max(implicitIndicatorWidth, implicitContentWidth)
    opacity: enabled ? 1 : 0.55
    HoverHandler { enabled: control.enabled; cursorShape: Qt.PointingHandCursor }
    indicator: Rectangle {
        implicitWidth: 42
        implicitHeight: 22
        x: control.mirrored ? control.width - width : 0
        y: Math.round((control.height - height) / 2)
        radius: height / 2
        color: control.checked ? control.theme.primary : control.theme.dark ? "#515b75" : "#8491ab"
        Behavior on color { ColorAnimation { duration: 130 } }
        Rectangle {
            anchors.fill: parent
            anchors.margins: -3
            radius: height / 2
            color: "transparent"
            border.color: control.theme.accent
            border.width: control.visualFocus ? 2 : control.hovered ? 1 : 0
        }
        Rectangle {
            x: 1 + control.visualPosition * (parent.width - width - 2)
            y: 1
            width: control.down ? 23 : 20
            height: 20
            radius: height / 2
            color: "white"
            Behavior on width { NumberAnimation { duration: 80 } }
            Behavior on x {
                enabled: !control.down
                NumberAnimation { duration: 165; easing.type: Easing.OutCubic }
            }
        }
    }
    contentItem: Text {
        leftPadding: !control.mirrored && text ? control.indicator.width + control.spacing : 0
        rightPadding: control.mirrored && text ? control.indicator.width + control.spacing : 0
        text: control.text
        font: control.font
        color: control.theme.text
        verticalAlignment: Text.AlignVCenter
        textFormat: Text.PlainText
        elide: Text.ElideRight
    }
}
