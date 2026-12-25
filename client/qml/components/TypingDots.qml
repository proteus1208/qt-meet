import QtQuick
import QtQuick.Controls
import "../theme"

Item {
    id: dots
    property string sender: ""
    readonly property Theme theme: Theme {}
    implicitWidth: label.implicitWidth + 34
    implicitHeight: label.implicitHeight
    Label {
        id: label
        text: dots.sender || qsTr("Typing")
        width: Math.min(implicitWidth,Math.max(0,dots.width-34))
        elide: Text.ElideRight
        textFormat: Text.PlainText
        font.pixelSize: 13
        color: dots.theme.accent
        anchors.verticalCenter: parent.verticalCenter
    }
    Repeater {
        model: dots.visible ? 3 : 0
        Rectangle {
            required property int index
            x: label.width + 6 + index*10
            width: 6; height: 6; radius: 3; color: dots.theme.accent
            anchors.verticalCenter: parent.verticalCenter
            SequentialAnimation on scale {
                loops: Animation.Infinite
                PauseAnimation { duration: index*120 }
                NumberAnimation { from: 0.62; to: 1.18; duration: 205; easing.type: Easing.InOutSine }
                NumberAnimation { from: 1.18; to: 0.62; duration: 235; easing.type: Easing.InOutSine }
                PauseAnimation { duration: 510-index*120 }
            }
        }
    }
}
