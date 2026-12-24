import QtQuick
import QtQuick.Controls
import QtMeet
import "theme"
import "components"

ApplicationWindow {
    id: window
    readonly property bool nativeCaption: Qt.platform.os === "windows" && !!Qt.ExpandedClientAreaHint
    flags: Qt.Window | Qt.WindowMinMaxButtonsHint | Qt.WindowCloseButtonHint
           | (nativeCaption ? Qt.ExpandedClientAreaHint | Qt.NoTitleBarBackgroundHint : 0)
    header: DesktopHeader { host: window; admin: false; visible: window.nativeCaption }
    width: 1240
    height: 800
    minimumWidth: 900
    minimumHeight: 620
    visible: true
    title: qsTr("QtMeet")
    Component.onCompleted: Qt.callLater(Session.startAutoLogin)
    color: theme.bg
    readonly property Theme theme: Theme {}
    font.family: Qt.platform.os === "windows" ? "Segoe UI" : Qt.application.font.family
    font.pixelSize: 14
    palette.window: theme.bg
    palette.windowText: theme.text
    palette.text: theme.text
    palette.base: theme.surface
    palette.button: theme.surfaceAlt
    palette.buttonText: theme.text
    palette.highlight: theme.primary
    palette.highlightedText: "white"
    palette.placeholderText: theme.textDim

    Loader {
        anchors.fill: parent
        sourceComponent: Session.loggedIn ? workspace : login
    }
    Component { id: login; LoginPage {} }
    Component {
        id: workspace
        StackView {
            initialItem: HomePage {}
        }
    }
}
