import QtQuick
import QtQuick.Controls
import "../theme"

Row {
    id: dots
    property string sender: ""
    readonly property Theme theme: Theme {}
    spacing: 4
    Repeater {
        model: 3
        Rectangle {
            required property int index
            width: 6; height: 6; radius: 3; color: dots.theme.accent
            anchors.verticalCenter: parent.verticalCenter
            SequentialAnimation on scale {
                running: dots.visible
                loops: Animation.Infinite
                PauseAnimation { duration: index*120 }
                NumberAnimation { from: 0.62; to: 1.18; duration: 205; easing.type: Easing.InOutSine }
                NumberAnimation { from: 1.18; to: 0.62; duration: 235; easing.type: Easing.InOutSine }
                PauseAnimation { duration: 510-index*120 }
            }
        }
    }
    Label {
        text: dots.sender ? qsTr(" %1 is typing").arg(dots.sender) : qsTr(" typing")
        font.pixelSize: 13; color: dots.theme.accent; textFormat: Text.PlainText
    }
}
