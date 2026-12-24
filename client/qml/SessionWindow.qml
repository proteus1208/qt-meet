import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "theme"
import "components"

ApplicationWindow {
    id: win
    objectName: "sessionWindow"
    property var sessionCall: null
    property var conversation: null
    property string kind
    property url sourceUrl
    property string mediaName
    property bool pinned: false
    property bool mini: false
    property rect regularBounds
    property bool wasMaximized: false
    readonly property bool compactable: (kind === "CallView" && sessionCall?.state === 3) || kind === "MeetingView"
    function switchSize() {
        if (!compactable || full) return
        if (!mini) {
            wasMaximized = visibility === Window.Maximized
            if (wasMaximized) showNormal()
            regularBounds = Qt.rect(x,y,width,height)
            mini = true
            width = 384
            height = 302
            x = regularBounds.x + Math.max(0, regularBounds.width - width - 16)
            y = regularBounds.y + Math.max(0, regularBounds.height - height - 16)
        } else {
            mini = false
            x = regularBounds.x
            y = regularBounds.y
            width = regularBounds.width
            height = regularBounds.height
            if (wasMaximized) showMaximized()
        }
        bringForward()
    }
    property bool closingNow: false
    readonly property Theme theme: Theme {}
    readonly property bool full: visibility === Window.FullScreen
    readonly property bool multimedia: kind === "PlayerPage" || kind === "ImageView"
    readonly property bool extended: Qt.platform.os === "windows" && !!Qt.ExpandedClientAreaHint
    property int previousMode: Window.Windowed
    transientParent: null
    // Keep Windows' native caption buttons, border, snap layout and DWM shadow.
    flags: Qt.Window | Qt.WindowMinMaxButtonsHint | Qt.WindowCloseButtonHint
           | (extended ? Qt.ExpandedClientAreaHint | Qt.NoTitleBarBackgroundHint : 0)
           | (pinned || mini ? Qt.WindowStaysOnTopHint : 0)
    width: kind === "CallView" ? 880 : 1050
    height: 700
    minimumWidth: mini ? 340 : multimedia ? 470 : 520
    minimumHeight: mini ? 238 : multimedia ? 315 : 550
    title: multimedia ? mediaName : (sessionCall ? (sessionCall.peerName || sessionCall.meetingTitle || sessionCall.channelName) : "") || qsTr("QtMeet")
    color: multimedia ? "#101117" : theme.bg
    font.family: Qt.platform.os === "windows" ? "Segoe UI" : Qt.application.font.family
    font.pixelSize: 14
    palette.windowText: theme.text
    palette.text: theme.text
    palette.buttonText: theme.text
    palette.window: theme.bg
    palette.base: theme.surface
    palette.button: theme.surfaceAlt
    palette.highlight: theme.primary
    palette.highlightedText: "white"
    palette.placeholderText: theme.textDim

    function bringForward() {
        if (visibility === Window.Minimized) showNormal()
        show()
        if (Qt.platform.pluginName !== "offscreen") raise()
        requestActivate()
    }
    function toggleFull() {
        if (mini) switchSize()
        if (kind === "PlayerPage" && view.item) { view.item.toggleFull(); return }
        if (!full) { previousMode = visibility; showFullScreen() }
        else if (previousMode === Window.Maximized) showMaximized()
        else showNormal()
    }
    Component.onCompleted: {
        if (!multimedia && kind !== "ChannelWatchView") conversation = Chat.createPanel(win)
        const args = multimedia ? {mediaName: mediaName, sourceUrl: sourceUrl}
                                : {sessionCall: sessionCall, conversation: conversation}
        view.setSource(Qt.resolvedUrl(kind + ".qml"),args)
        bringForward()
    }
    onClosing: close => {
        if (closingNow) return
        closingNow = true
        view.active = false
        if (sessionCall && sessionCall.state) {
            if (sessionCall.state === 2) sessionCall.rejectCall()
            else sessionCall.hangup()
        }
        if (kind === "PlayerPage" && Explorer.mediaUrl === sourceUrl) Explorer.clearMedia()
        destroy()
    }
    Connections {
        target: win.sessionCall
        function onStateChanged() { if (!win.closingNow && win.sessionCall.state === 0) win.close() }
    }
    Connections {
        target: Session
        function onSessionChanged() { if (!Session.loggedIn && !win.closingNow) win.close() }
    }
    Shortcut { sequence: "F11"; onActivated: win.toggleFull() }
    Shortcut { enabled: win.kind !== "PlayerPage" && win.full; sequence: "Escape"; onActivated: win.toggleFull() }
    header: Rectangle {
        visible: !win.full
        height: visible ? 42 : 0
        color: win.multimedia ? "#181b23" : win.theme.surface
        MouseArea {
            anchors.fill: parent
            onPressed: win.startSystemMove()
            onDoubleClicked: win.visibility === Window.Maximized ? win.showNormal() : win.showMaximized()
        }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: win.extended ? 150 : 10
            spacing: win.theme.gapSm
            Glyph { name: win.kind === "ImageView" ? "image" : win.multimedia ? "play" : "video"; size: 18; color: win.multimedia ? "#c3c9df" : win.theme.accent }
            Label {
                Layout.fillWidth: true
                text: win.title
                elide: Text.ElideMiddle
                textFormat: Text.PlainText
                font.weight: Font.DemiBold
                color: win.multimedia ? "white" : win.theme.text
            }
            ActionButton {
                objectName: "miniMode"
                visible: win.compactable
                implicitHeight: 32; iconSize: 18
                glyph: win.mini ? "expand" : "mini"
                kind: win.mini ? "selected" : "quiet"
                hint: win.mini ? qsTr("Restore full controls") : qsTr("Compact floating window")
                onClicked: win.switchSize()
            }
            ActionButton {
                visible: !win.mini
                implicitHeight: 32; iconSize: 16; glyph: "pin"
                hint: win.pinned ? qsTr("Unpin window") : qsTr("Always on top")
                kind: win.pinned ? "selected" : "quiet"
                ink: win.multimedia && !hovered && !win.pinned ? "white" : win.theme.text
                onClicked: { win.pinned = !win.pinned; win.show() }
            }
            ActionButton {
                visible: !win.mini
                implicitHeight: 32; iconSize: 16; glyph: "expand"; kind: "quiet"
                ink: win.multimedia && !hovered ? "white" : win.theme.text
                hint: qsTr("Fullscreen (F11)")
                onClicked: win.toggleFull()
            }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: win.theme.border }
    }
    Loader {
        id: view
        anchors.fill: parent
        onStatusChanged: if (status === Loader.Error) Qt.callLater(win.close)
    }
    Row {
        visible: win.mini && !!win.sessionCall
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 8
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 10
        ActionButton {
            hint: win.sessionCall?.micEnabled ? qsTr("Mute") : qsTr("Unmute")
            enabled: !!win.sessionCall?.hasMicrophone
            glyph: "mic"
            kind: win.sessionCall?.micEnabled ? "selected" : "secondary"
            ink: win.sessionCall?.micEnabled ? win.theme.accent : win.theme.danger
            cornerRadius: 21
            onClicked: win.sessionCall.micEnabled = !win.sessionCall.micEnabled
        }
        ActionButton {
            hint: win.sessionCall?.screenSharing ? qsTr("Stop sharing") : qsTr("Toggle camera")
            glyph: win.sessionCall?.screenSharing ? "stop" : "video"
            kind: win.sessionCall?.screenSharing ? "danger" : win.sessionCall?.cameraEnabled ? "selected" : "secondary"
            cornerRadius: 21
            onClicked: {
                if (win.sessionCall.screenSharing) win.sessionCall.screenSharing=false
                else win.sessionCall.cameraEnabled=!win.sessionCall.cameraEnabled
            }
        }
        ActionButton {
            hint: qsTr("Leave"); glyph: "phone"; kind: "danger"; cornerRadius: 21
            onClicked: win.kind === "MeetingView" ? win.sessionCall.leaveMeeting() : win.sessionCall.hangup()
        }
    }
    ActionButton {
        visible: win.full && win.kind !== "PlayerPage"
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: win.theme.gapSm
        opacity: hovered ? 1 : 0.6
        hint: qsTr("Exit fullscreen")
        glyph: "expand"
        onClicked: win.toggleFull()
    }
}
