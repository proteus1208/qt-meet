import QtQuick
import QtQuick.Layouts
import "../theme"

Item {
    id: handle
    readonly property Theme theme: Theme {}
    required property real paneWidth
    property bool reverse: false
    signal resized(real value)
    signal reset()
    Layout.fillHeight: true
    Layout.preferredWidth: 1
    z: 8
    Rectangle { anchors.fill: parent; color: handle.theme.border }
    Rectangle {
        anchors.centerIn: parent
        radius: 2
        color: handle.theme.accent
        width: mouse.pressed ? 4 : 3
        opacity: mouse.pressed ? 1 : mouse.containsMouse ? 0.78 : 0
        height: mouse.pressed ? parent.height : Math.min(parent.height,mouse.containsMouse ? 82 : 24)
        Behavior on opacity { NumberAnimation { duration: 105 } }
        Behavior on height { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }
    }
    MouseArea {
        id: mouse
        anchors.centerIn: parent
        width: 10; height: parent.height
        hoverEnabled: true
        cursorShape: Qt.SplitHCursor
        preventStealing: true
        property real startX
        property real startWidth
        onPressed: event => {
            startX = mapToItem(null,event.x,0).x
            startWidth = handle.paneWidth
        }
        onPositionChanged: event => {
            if (pressed) handle.resized(startWidth + (handle.reverse ? -1 : 1) * (mapToItem(null,event.x,0).x - startX))
        }
        onDoubleClicked: handle.reset()
    }
}
