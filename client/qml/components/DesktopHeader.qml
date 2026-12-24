import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme"

Rectangle {
    id: bar
    required property var host
    property bool admin: false
    readonly property Theme theme: Theme {}
    implicitHeight: 40
    gradient: Gradient {
        orientation: Gradient.Horizontal
        GradientStop { position: 0; color: bar.admin ? "#122741" : bar.theme.dark ? "#1b2035" : "#f3f2ff" }
        GradientStop { position: 1; color: bar.admin ? "#0d1d34" : bar.theme.dark ? "#202743" : "#e6e5fc" }
    }
    MouseArea {
        anchors.fill: parent
        anchors.rightMargin: 150
        onPressed: mouse => { if (mouse.button === Qt.LeftButton) bar.host.startSystemMove() }
        onDoubleClicked: bar.host.visibility === Window.Maximized ? bar.host.showNormal() : bar.host.showMaximized()
    }
    RowLayout {
        anchors.verticalCenter: parent.verticalCenter
        x: 18
        spacing: 10
        Image { source: "../theme/AppIcon.svg"; sourceSize: Qt.size(24,24) }
        Label { text: "QtMeet"; color: bar.admin ? "#f2f7ff" : bar.theme.text; font.pixelSize: 17; font.bold: true }
        Rectangle { visible: bar.admin; width: 1; height: 17; color: "#506683" }
        Label { visible: bar.admin; text: qsTr("Server administration"); color: "#d2e5ff" }
    }
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: bar.admin ? "#233c56" : bar.theme.border }
}
