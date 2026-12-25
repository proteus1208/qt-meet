import QtQuick
import QtQuick.Controls
import QtMeet
import "theme"
import "components"

ApplicationWindow {
    id: window
    readonly property bool nativeCaption: Qt.platform.os === "windows"
    flags: Qt.Window | Qt.WindowSystemMenuHint | Qt.WindowMinMaxButtonsHint | Qt.WindowCloseButtonHint
           | (nativeCaption ? Qt.FramelessWindowHint : 0)
    header: DesktopHeader {
        host: window; admin: false; visible: window.nativeCaption
        id: caption
        notices: Session.loggedIn ? Session.account.notices || [] : []
        tools: [
            ActionButton {
                objectName:"headerNoticeButton"
                visible:caption.notices.length>0
                glyph:"announce"; kind:"quiet"; implicitHeight:32
                hint:qsTr("Read notice")
                onClicked:window.readNotice(caption.noticeId)
            }
        ]
    }
    signal readNotice(string id)
    width: 1240
    height: 800
    minimumWidth: 500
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
            initialItem: HomePage {
                id: home
                Connections { target:window; function onReadNotice(id) { home.showNotice(id) } }
            }
        }
    }
}
