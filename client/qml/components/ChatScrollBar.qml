import QtQuick
import QtQuick.Controls
import "../theme"

ScrollBar {
    id: bar
    readonly property Theme theme: Theme {}
    interactive: true
    hoverEnabled: true
    policy: ScrollBar.AsNeeded
    implicitWidth:18; width:18
    leftPadding:10; rightPadding:0; topPadding:0; bottomPadding:0
    enabled:size<1
    HoverHandler { cursorShape:Qt.PointingHandCursor }
    minimumSize: height>0 ? Math.min(1,32/height) : 0
    z: 20
    // Keep the full grab target even with a three-pixel thumb.
    onPositionChanged: reveal.restart()
    Timer { id: reveal; interval: 550 }
    background: Item {
        Rectangle {
            anchors.right:parent.right; anchors.rightMargin:0.5
            width: 7; height: parent.height; radius: 3.5
            color: bar.theme.textDim
            opacity: bar.enabled && (bar.hovered || bar.active || bar.pressed || reveal.running) ? 0.16 : 0
            Behavior on opacity { NumberAnimation { duration: 120 } }
        }
    }
    contentItem: Item {
        Rectangle {
            objectName: "scrollThumb"
            anchors.horizontalCenter: parent.horizontalCenter
            width: 3; height: parent.height; radius: 1.5
            color: bar.pressed ? bar.theme.accent : bar.hovered ? bar.theme.text : bar.theme.textDim
            opacity: !bar.enabled ? 0 : bar.pressed || bar.hovered ? 1 : bar.active || reveal.running ? 0.84 : 0.48
            Behavior on opacity { NumberAnimation { duration: 120 } }
            Behavior on color { ColorAnimation { duration: 110 } }
        }
    }
}
