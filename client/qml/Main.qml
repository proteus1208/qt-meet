import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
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
        notices: Session.loggedIn && !Session.locked ? Session.account.notices || [] : []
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

    Shortcut { sequence:"Ctrl+L"; enabled:Session.loggedIn && !Session.locked; onActivated:Session.lock() }
    Popup {
        id: shield
        objectName:"privacyLock"
        parent:Overlay.overlay
        y:caption.visible?caption.height:0
        width:parent.width; height:parent.height-y
        modal:true; focus:true; z:999999
        visible:Session.loggedIn && Session.locked
        closePolicy:Popup.NoAutoClose
        background:Rectangle { color:window.theme.bg }
        onOpened:{ lockError.text=""; unlockKey.forceActiveFocus() }
        onClosed: unlockKey.clear()
        Connections {
            target:Session
            function onUnlockFailed(reason) { lockError.text=reason; unlockKey.selectAll(); unlockKey.forceActiveFocus() }
        }
        ColumnLayout {
            anchors.centerIn: parent; spacing:15; width:Math.min(330,parent.width-32)
            Label { Layout.alignment:Qt.AlignHCenter; text:qsTr("QtMeet is locked"); font.pixelSize:23; font.bold:true }
            Label { Layout.alignment:Qt.AlignHCenter; text:qsTr("Enter your login password"); color:window.theme.textMuted }
            Field {
                id:unlockKey; objectName:"unlockPassword"; Layout.fillWidth:true
                echoMode:TextInput.Password; placeholderText:qsTr("Password")
                onAccepted:Session.unlock(text)
            }
            Label { id:lockError; visible:!!text; color:window.theme.danger; wrapMode:Text.Wrap; Layout.fillWidth:true }
            ActionButton {
                objectName:"unlockSession"; Layout.fillWidth:true; text:qsTr("Unlock"); kind:"primary"
                enabled:!!unlockKey.text; onClicked:Session.unlock(unlockKey.text)
            }
        }
    }
    Loader {
        visible:!Session.locked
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
