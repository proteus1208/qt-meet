import QtQuick
import "../theme"

Row {
    readonly property Theme theme: Theme {}
    property color wordmark: theme.text
    property bool compact: false
    spacing: 12
    Rectangle {
        width: 40
        height: 40
        radius: 13
        gradient: Gradient {
            GradientStop { position: 0; color: "#a294ff" }
            GradientStop { position: 1; color: "#6446db" }
        }
        Rectangle {
            x: 8; y: 12; width: 17; height: 15; radius: 4; color: "white"
        }
        Rectangle {
            x: 10; y: 23; width: 6; height: 6; rotation: 45; color: "white"
        }
        Rectangle {
            x: 27; y: 13; width: 5; height: 13; radius: 2; color: "white"
        }
    }
    Text {
        font.family: Qt.platform.os === "windows" ? "Segoe UI" : Qt.application.font.family
        anchors.verticalCenter: parent.verticalCenter
        visible: !parent.compact
        text: "QtMeet"
        color: parent.wordmark
        font.pixelSize: 24
        font.weight: Font.DemiBold
        font.letterSpacing: -0.7
    }
}
