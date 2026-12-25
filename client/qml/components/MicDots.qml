import QtQuick

Row {
    id: meter
    required property int level
    property color ink: "#56deb1"
    property color quiet: "#8e9aad"
    property int dot: 4
    spacing: Math.round(dot*0.65)
    height: dot*5
    Repeater {
        model: [0.58, 1, 0.72]
        delegate: Rectangle {
            required property real modelData
            anchors.verticalCenter: parent.verticalCenter
            width: meter.dot
            height: width + Math.round(Math.min(12,Math.max(0,meter.level))/12 * (meter.height-width) * modelData)
            radius: width/2
            color: meter.level ? meter.ink : meter.quiet
            Behavior on height { NumberAnimation { duration: 95; easing.type: Easing.OutQuad } }
        }
    }
}
