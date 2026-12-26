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
    property var playlist: []
    readonly property int playlistIndex: playlist.findIndex(e=>String(e.url)===String(sourceUrl))
    function playAt(index) {
        if (!multimedia || !playlist.length) return
        const entry=playlist[(index+playlist.length)%playlist.length]
        if (!entry || String(entry.url)===String(sourceUrl)) return
        const previous=view.item?.previousMode
        view.source=""
        mediaName=entry.name
        sourceUrl=entry.url
        view.setSource(Qt.resolvedUrl(kind+".qml"),{mediaName:mediaName,sourceUrl:sourceUrl})
        if (kind==="PlayerPage" && full && view.item) view.item.previousMode=previous
    }
    property bool pinned: false
    property bool mini: false
    property rect regularBounds
    property bool wasMaximized: false
    readonly property bool compactable: (kind === "CallView" && sessionCall?.state === 3) || kind === "MeetingView"
    function switchSize() {
        if (!compactable || full) return
        if (!mini) {
            wasMaximized = visibility === Window.Maximized
            if (wasMaximized) Shell.setMaximized(win,false)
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
            if (wasMaximized) Shell.setMaximized(win,true)
        }
        bringForward()
    }
    property bool closingNow: false
    readonly property Theme theme: Theme {}
    readonly property bool full: visibility === Window.FullScreen
    readonly property bool multimedia: kind === "PlayerPage" || kind === "ImageView"
    readonly property bool extended: Qt.platform.os === "windows"
    property int previousMode: Window.Windowed
    transientParent: null
    flags: Qt.Window | Qt.WindowSystemMenuHint | Qt.WindowMinMaxButtonsHint | Qt.WindowCloseButtonHint
           | (extended ? Qt.FramelessWindowHint : 0)
           | (pinned || mini ? Qt.WindowStaysOnTopHint : 0)
    width: kind === "CallView" ? 880 : 1050
    height: 700
    minimumWidth: mini ? 340 : multimedia ? 470 : 520
    minimumHeight: mini ? 238 : multimedia || kind==="ChannelWatchView" ? 315 : 470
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

    function openMeetingChat() {
        if (mini) switchSize()
        bringForward()
        if (kind==="MeetingView" && view.item) view.item.openChat()
    }
    property int beforeLock: Window.Hidden
    Connections {
        target:Session
        function onLockChanged() {
            if (Session.locked) { win.beforeLock=win.visibility; win.hide() }
            else if (Session.loggedIn && !win.closingNow && win.beforeLock!==Window.Hidden)
                win.visibility=win.beforeLock
        }
    }
    function bringForward() {
        if (Session.locked) { beforeLock=Window.Windowed; return }
        if (visibility === Window.Minimized) Shell.setMaximized(win,false)
        show()
        if (Qt.platform.pluginName !== "offscreen") raise()
        requestActivate()
    }
    function toggleFull() {
        if (mini) switchSize()
        if (kind === "PlayerPage" && view.item) { view.item.toggleFull(); return }
        if (!full) {
            previousMode = visibility
            if (previousMode === Window.Maximized) Shell.setMaximized(win,false)
            showFullScreen()
        } else Shell.setMaximized(win,previousMode === Window.Maximized)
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
    Shortcut { enabled: win.kind !== "PlayerPage" && win.full && !view.item?.focused; sequence: "Escape"; onActivated: win.toggleFull() }
    header: DesktopHeader {
        host: win
        visible: !win.full
        session: true
        multimedia: true
        symbol: win.kind === "ImageView" ? "image" : win.multimedia ? "play" : win.kind==="ChannelWatchView" ? "live" : win.kind==="CallView" ? "phone" : "people"
        tools: [
            ActionButton {
                objectName: "miniMode"
                visible: win.compactable
                implicitHeight: 32; iconSize: 18
                glyph: win.mini ? "expand" : "mini"
                kind: win.mini ? "selected" : "quiet"
                hint: win.mini ? qsTr("Restore full controls") : qsTr("Compact floating window")
                onClicked: win.switchSize()
            },
            ActionButton {
                visible: !win.mini
                implicitHeight: 32; iconSize: 16; glyph: "pin"
                hint: win.pinned ? qsTr("Unpin window") : qsTr("Always on top")
                kind: win.pinned ? "selected" : "quiet"
                ink: win.multimedia && win.theme.dark && !hovered && !win.pinned ? "white" : win.theme.text
                onClicked: { win.pinned = !win.pinned; win.show() }
            },
            ActionButton {
                visible: !win.mini
                implicitHeight: 32; iconSize: 16; glyph: "expand"; kind: "quiet"
                ink: win.multimedia && win.theme.dark && !hovered ? "white" : win.theme.text
                hint: qsTr("Fullscreen (F11)")
                onClicked: win.toggleFull()
            }
        ]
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
}
