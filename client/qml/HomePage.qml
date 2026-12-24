import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "theme"
import "components"

Page {
    id: page
    objectName: "home"
    readonly property Theme theme: Theme {}
    property int currentNav: 0
    property real menuSize: 0
    readonly property real railWidth: width<740 ? 76 : Math.min(width-580,menuSize || (width<1100 ? 76 : 184))
    readonly property bool compact: railWidth < 150
    readonly property var sections: [qsTr("Chats"), qsTr("People"), qsTr("Meetings"),
                                     qsTr("Files"), qsTr("Live channels"), qsTr("Transfers"),qsTr("Wallet")]
    readonly property var icons: ["chat", "people", "video", "folder", "live", "transfer","gift"]
    background: Rectangle { color: page.theme.bg }
    Component.onCompleted: Chat.searchUsers("")

    function navigate(index) {
        currentNav = index
        if (index < 2 && chats.narrow) chats.showDirectory = true
        if (index === 1)
            chats.findPeople()
        if (index === 3)
            Explorer.refresh()
        if (index === 4)
            Call.refreshChannels()
    }
    function notify(message, error = false, isMessage = false) {
        notice.isMessage = isMessage
        notice.text = message
        notice.color = error ? theme.danger : theme.text
        hideNotice.restart()
    }
    Component { id: floating; SessionWindow {} }
    property var windows: []
    function launch(values) {
        const win = floating.createObject(page,values)
        if (!win) return
        windows = windows.concat([win])
        win.closing.connect(() => { page.windows = page.windows.filter(w => w && w !== win) })
    }
    Connections {
        target: Call
        function onWindowRequested(controller) {
            if (!Session.loggedIn) return
            for (const win of page.windows) {
                if (win && win.sessionCall === controller) { win.bringForward(); return }
            }
            const source = controller.state === 4 ? "MeetingView"
                         : controller.state === 5 ? "ChannelWatchView" : "CallView"
            page.launch({kind: source, sessionCall: controller})
        }
        function onCallEnded(reason) {
            if (reason === "declined")
                page.notify(qsTr("Call declined."))
            if (reason === "peer_left")
                page.notify(qsTr("The other person disconnected."))
        }
        function onErrorOccurred(message) { page.notify(message, true) }
    }
    Connections {
        target: Chat
        function onErrorOccurred(reason) { page.notify(reason, true) }
        function onVisibleThreadChanged() {
            if (Chat.visibleThread && notice.isMessage) hideNotice.stop()
        }
        function onIncomingMessage(fromName, text) {
            if (!Shell.notificationsEnabled) return
            if (!page.Window.window.active || !page.Window.window.visible || page.Window.window.visibility === Window.Minimized)
                Shell.notifyMessage(fromName, text)
            else
                page.notify(fromName + "   ·   " + text.slice(0, 96), false, true)
        }
        function onDownloaded(path) { page.notify(qsTr("Saved to %1").arg(path)) }
    }
    Connections {
        target: Explorer
        function onPlayRequested(name) {
            hideNotice.stop()
            page.launch({kind: "PlayerPage", mediaName: name, sourceUrl: Explorer.mediaUrl})
        }
        function onImageRequested(url,name) {
            page.launch({kind: "ImageView", mediaName: name, sourceUrl: url})
        }
        function onDownloadStarted(name) { page.notify(qsTr("Downloading %1").arg(name)) }
        function onErrorOccurred(message) { page.notify(message, true) }
    }
    Connections {
        target: Session
        function onStorageError(message) { page.notify(message, true) }
    }
    Connections {
        target: Shell
        function onShowHotkeyFailed(message) { page.notify(message, true) }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: page.railWidth
            color: page.theme.rail
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 15
                spacing: 6
                Brand {
                    Layout.leftMargin: page.compact ? 7 : 10
                    Layout.topMargin: 12
                    visible: Qt.platform.os !== "windows"
                    Layout.bottomMargin: 15
                    compact: page.compact
                }
                Repeater {
                    model: page.sections
                    ActionButton {
                        required property string modelData
                        required property int index
                        objectName: "nav" + index
                        Layout.fillWidth: true
                        Layout.preferredHeight: page.height < 660 ? 37 : 43
                        alignLeft: !page.compact
                        kind: page.currentNav === index ? "selected" : "quiet"
                        glyph: page.icons[index]
                        iconSize: 21
                        text: page.compact ? "" : modelData
                        hint: page.compact ? modelData : ""
                        onClicked: page.navigate(index)
                    }
                }
                Item { Layout.fillHeight: true }
                ActionButton {
                    Layout.fillWidth: true
                    alignLeft: !page.compact
                    kind: "quiet"
                    text: page.compact ? "" : qsTr("Settings")
                    hint: page.compact ? qsTr("Settings") : ""
                    glyph: "settings"
                    objectName: "openSettings"
                    onClicked: settings.open()
                }
                ActionButton {
                    objectName: "signOut"
                    Layout.fillWidth: true
                    alignLeft: !page.compact
                    kind: "quiet"
                    text: page.compact ? "" : qsTr("Sign out")
                    hint: page.compact ? qsTr("Sign out") : ""
                    glyph: "exit"
                    onClicked: Session.logout()
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    Layout.topMargin: 10
                    Layout.bottomMargin: 10
                    color: page.theme.border
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.margins: 6
                    spacing: page.theme.gap
                    Avatar { name: Session.displayName; seed: Session.userId; presence: 1 }
                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: !page.compact
                        spacing: 2
                        Label {
                            Layout.fillWidth: true
                            text: Session.displayName
                            textFormat: Text.PlainText
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        RowLayout {
                            spacing: 4
                            Coin { size: 15 }
                            Label {
                                Layout.fillWidth: true
                                text: String(Session.account.credits || 0) + (Session.account.premium ? "  ✦" : "")
                                color: page.theme.textMuted
                                elide: Text.ElideRight; font.pixelSize: 12; font.weight: Font.DemiBold
                            }
                        }
                    }
                }
            }
        }
        PaneHandle {
            paneWidth: page.railWidth
            onResized: value => page.menuSize = Math.min(278,Math.max(76,value))
            onReset: page.menuSize = 0
        }
        Flickable {
            id: workspace
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: page.currentNav < 2 ? width : Math.max(770,width)
            contentHeight: height
            ScrollBar.horizontal: ScrollBar {}
            StackLayout {
            width: workspace.contentWidth
            height: workspace.height
            currentIndex: Math.max(0, page.currentNav - 1)
            ChatPage {
                id: chats
                people: page.currentNav === 1
                onChatsRequested: page.navigate(0)
                onPeopleRequested: page.navigate(1)
                onMeetingRequested: page.navigate(2)
            }
            MeetingsPage {}
            ExplorerPage {}
            ChannelsPage {}
            TransfersPage {}
            Item { WalletPage {
                anchors.fill: parent; anchors.margins: 20
                onAdminRequested: { page.navigate(0); Chat.openConversationWith(Session.account.adminId,"Admin"); chats.showThread() }
            } }
            }
        }
    }

    Dialog {
        id: settings
        objectName: "settingsDialog"
        modal: true
        anchors.centerIn: parent
        width: 380
        padding: page.theme.inset
        onOpened: {
            birthday.text = Chat.birthday
            shortcut.text = Shell.showHotkey
            dark.checked = Shell.darkMode
            notifications.checked = Shell.notificationsEnabled
        }
        background: PanelSurface { color: page.theme.surface; radius: 18; border.color: page.theme.border }
        contentItem: ColumnLayout {
            spacing: page.theme.gapLg
            Label { text: qsTr("Settings"); font.pixelSize: 23; font.weight: Font.DemiBold }
            Toggle { id: dark; objectName: "darkMode"; text: qsTr("Dark theme") }
            Toggle { id: notifications; objectName: "notifications"; text: qsTr("Message notifications") }
            RowLayout {
                Layout.fillWidth: true
                Toggle {
                    objectName: "startAtLogin"
                    enabled: Shell.installedClient
                    checked: Shell.startAtLogin
                    onClicked: Shell.startAtLogin = checked
                    text: qsTr("Start with Windows")
                }
                Item { Layout.fillWidth: true }
                Label { visible: !Shell.installedClient; text: qsTr("Installer only"); color: page.theme.textDim; font.pixelSize: 12 }
            }
            Field {
                id: birthday
                Layout.fillWidth: true
                placeholderText: qsTr("My birthday · MM-DD (optional)")
                maximumLength: 5
                readonly property bool valid: !text || (text.length === 5 && Date.fromLocaleString(Qt.locale("en_US"),"2000-"+text,"yyyy-MM-dd").getTime() > 0)
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: birthday.valid ? page.theme.textMuted : page.theme.danger
                text: birthday.valid ? qsTr("People with you in their chat list get a reminder on the day. Clear the date to opt out.") : qsTr("Enter a valid month and day, for example 04-26.")
            }
            Label { text: qsTr("Show window shortcut"); color: page.theme.textMuted }
            Field { id: shortcut; Layout.fillWidth: true; placeholderText: "Ctrl+Shift+Q" }
            Label {
                text: qsTr("Server   %1 · %2").arg(Session.serverHost).arg(Session.serverPort)
                Layout.fillWidth: true
                elide: Text.ElideRight
                textFormat: Text.PlainText
                color: page.theme.textMuted
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ActionButton { text: qsTr("Cancel"); kind: "quiet"; onClicked: settings.close() }
                ActionButton {
                    text: qsTr("Save")
                    enabled: birthday.valid
                    kind: "primary"
                    onClicked: {
                        if (birthday.text !== Chat.birthday) Chat.personal("BIRTHDAY",0,false,birthday.text)
                        Shell.darkMode = dark.checked
                        Shell.notificationsEnabled = notifications.checked
                        Shell.showHotkey = shortcut.text.trim()
                        settings.close()
                    }
                }
            }
        }
    }
    Rectangle {
        parent: page.Overlay.overlay
        visible: hideNotice.running
        anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
        y: 16
        width: Math.min(page.width - 60, notice.implicitWidth + 46)
        height: notice.height + 24
        color: page.theme.surfaceHover
        radius: 12
        border.color: "#565977"
        Label {
            id: notice
            property bool isMessage: false
            anchors.centerIn: parent
            width: parent.width - 40
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }
        TapHandler { onTapped: hideNotice.stop() }
        Timer { id: hideNotice; interval: 4800 }
    }
}
