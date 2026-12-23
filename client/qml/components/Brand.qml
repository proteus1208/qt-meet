import QtQuick
import "../theme"

Row {
    readonly property Theme theme: Theme {}
    property color wordmark: theme.text
    property bool compact: false
    spacing: 12
    Image {
        width: 40
        height: 40
        source: "../theme/AppIcon.svg"
        sourceSize: Qt.size(80, 80)
        mipmap: true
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
