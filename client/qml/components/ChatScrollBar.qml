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
    leftPadding:4; rightPadding:4; topPadding:0; bottomPadding:0
    enabled:size<1
    HoverHandler { cursorShape:Qt.PointingHandCursor }
    minimumSize: height>0 ? Math.min(1,32/height) : 0
    z: 20
    background: Item {}
    contentItem: Rectangle {
        implicitWidth: 8
        radius: 4
        color: bar.pressed ? bar.theme.accent : bar.theme.textDim
        opacity: bar.size>=1 ? 0 : bar.pressed || bar.hovered ? 0.94 : bar.active ? 0.65 : 0.32
        Behavior on opacity { NumberAnimation { duration: 130 } }
    }
}
