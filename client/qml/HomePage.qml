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
    readonly property bool compact: width < 1100
    readonly property var sections: [qsTr("Chats"), qsTr("People"), qsTr("Meetings"),
                                     qsTr("Files"), qsTr("Live channels"), qsTr("Transfers")]
    readonly property var icons: ["chat", "people", "video", "folder", "live", "transfer"]
    background: Rectangle { color: page.theme.bg }
    Component.onCompleted: Chat.searchUsers("")

    function navigate(index) {
        currentNav = index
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
    Connections {
        target: Call
        function onStateChanged() {
            const view = page.StackView.view
            if (!view || !Session.loggedIn)
                return
            if (Call.state === 0 && view.currentItem
                    && ["MeetingView", "CallView", "ChannelWatchView"].includes(view.currentItem.objectName)) {
                view.pop(StackView.Immediate)
            } else if ([1, 2, 4, 5].includes(Call.state)) {
                settings.close()
                const source = Call.state === 4 ? "MeetingView.qml"
                             : Call.state === 5 ? "ChannelWatchView.qml" : "CallView.qml"
                view.push(Qt.resolvedUrl(source), StackView.Immediate)
            }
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
            page.StackView.view.push(Qt.resolvedUrl("PlayerPage.qml"), { mediaName: name })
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
            Layout.preferredWidth: page.compact ? 84 : 210
            color: page.theme.rail
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 15
                spacing: 6
                Brand {
                    Layout.leftMargin: page.compact ? 7 : 10
                    Layout.topMargin: 12
                    Layout.bottomMargin: 35
                    compact: page.compact
                }
                Repeater {
                    model: page.sections
                    ActionButton {
                        required property string modelData
                        required property int index
                        objectName: "nav" + index
                        Layout.fillWidth: true
                        Layout.preferredHeight: 46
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
                    spacing: 12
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
                        Label { text: qsTr("Online"); color: page.theme.textMuted; font.pixelSize: 12 }
                    }
                }
            }
        }
        Rectangle { Layout.fillHeight: true; Layout.preferredWidth: 1; color: page.theme.border }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: Math.max(0, page.currentNav - 1)
            ChatPage {
                id: chats
                people: page.currentNav === 1
                onPeopleRequested: page.navigate(1)
                onMeetingRequested: page.navigate(2)
            }
            MeetingsPage {}
            ExplorerPage {}
            ChannelsPage {}
            TransfersPage {}
        }
    }

    Dialog {
        id: settings
        objectName: "settingsDialog"
        modal: true
        anchors.centerIn: parent
        width: 380
        padding: 24
        onOpened: {
            shortcut.text = Shell.showHotkey
            dark.checked = Shell.darkMode
            notifications.checked = Shell.notificationsEnabled
        }
        background: Rectangle { color: page.theme.surface; radius: 18; border.color: page.theme.border }
        contentItem: ColumnLayout {
            spacing: 15
            Label { text: qsTr("Settings"); font.pixelSize: 23; font.weight: Font.DemiBold }
            Switch { id: dark; objectName: "darkMode"; text: qsTr("Dark theme") }
            Switch { id: notifications; objectName: "notifications"; text: qsTr("Message notifications") }
            RowLayout {
                Layout.fillWidth: true
                Switch {
                    objectName: "startAtLogin"
                    opacity: 0.55
                    enabled: false
                    checked: false
                    text: qsTr("Start with Windows")
                }
                Item { Layout.fillWidth: true }
                Label { text: qsTr("Installer only"); color: page.theme.textDim; font.pixelSize: 12 }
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
                    kind: "primary"
                    onClicked: {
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
