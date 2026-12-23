import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtMeet.Server
import QtMeet
import "theme"
import "components"

ApplicationWindow {
    id: window
    width: 1120
    height: 740
    minimumWidth: 960
    minimumHeight: 620
    visible: true
    title: qsTr("QtMeet Server")
    DatabaseDialog { id: databaseDialog }
    color: theme.bg

    readonly property Theme theme: Theme {}
    property int currentPage: 0 // 0 Service, 1 Library, 2 Channels, 3 Users, 4 Settings

    font.family: Qt.platform.os === "windows" ? "Segoe UI" : Qt.application.font.family
    font.pixelSize: 14
    palette.window: theme.bg
    palette.windowText: theme.text
    palette.text: theme.text
    palette.base: theme.surfaceAlt
    palette.button: theme.surfaceAlt
    palette.buttonText: theme.text
    palette.highlight: theme.primary
    palette.highlightedText: "white"
    palette.placeholderText: theme.textDim

    Dialog {
        id: resetDialog
        anchors.centerIn: parent
        modal: true
        width: 404
        padding: 24
        property var userId
        property string account
        onClosed: { password.clear(); confirmPassword.clear() }
        onOpened: password.forceActiveFocus()
        background: Rectangle { radius: 16; color: window.theme.surface; border.color: window.theme.border }
        contentItem: ColumnLayout {
            spacing: 14
            Label { text: qsTr("Reset password"); font.pixelSize: 22; font.bold: true }
            Label {
                Layout.fillWidth: true
                text: qsTr("This will sign @%1 out on all devices.").arg(resetDialog.account)
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: window.theme.textMuted
            }
            Field {
                id: password
                Layout.fillWidth: true
                echoMode: TextInput.Password
                placeholderText: qsTr("New password")
            }
            Field {
                id: confirmPassword
                Layout.fillWidth: true
                echoMode: TextInput.Password
                placeholderText: qsTr("Confirm new password")
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ActionButton { kind: "quiet"; text: qsTr("Cancel"); onClicked: resetDialog.close() }
                ActionButton {
                    kind: "primary"
                    text: qsTr("Reset password")
                    enabled: password.text.length > 0 && password.text === confirmPassword.text && Admin.running
                    onClicked: {
                        if (Admin.resetPassword(resetDialog.userId, password.text)) {
                            resetDialog.close()
                            toast.show(qsTr("Password updated."), false)
                        }
                    }
                }
            }
        }
    }
    FolderDialog {
        id: folderDialog
        title: qsTr("Select folder to host")
        currentFolder: Admin.hostedFolder.length
                       ? ("file:///" + String(Admin.hostedFolder).replace(/\\/g, "/"))
                       : ""
        onAccepted: Admin.chooseFolder(selectedFolder)
    }

    Connections {
        target: Admin
        function onErrorOccurred(message) { toast.show(message, true) }
    }

    function userInitials(name) {
        const parts = String(name || "").trim().split(/\s+/)
        if (parts.length >= 2)
            return (parts[0][0] + parts[1][0]).toUpperCase()
        return String(name || "?").substring(0, 2).toUpperCase()
    }

    function userMatches(row, query) {
        if (!query || query.length === 0)
            return true
        const q = query.toLowerCase()
        const name = String(row.name || "").toLowerCase()
        const user = String(row.username || "").toLowerCase()
        return name.indexOf(q) >= 0 || user.indexOf(q) >= 0
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ── Sidebar ──────────────────────────────────────────────────
        Rectangle {
            Layout.preferredWidth: 220
            Layout.fillHeight: true
            color: window.theme.surface
            border.color: window.theme.border
            border.width: 0

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 8

                Brand { Layout.margins: 9 }
                Label {
                    Layout.leftMargin: 10
                    Layout.bottomMargin: 16
                    text: qsTr("Server administration")
                    color: window.theme.textMuted
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 28
                    Layout.topMargin: 8
                    radius: 14
                    color: Admin.running ? window.theme.successSoft : window.theme.surfaceAlt
                    border.color: Admin.running ? window.theme.success : window.theme.border
                    border.width: 1
                    Row {
                        anchors.centerIn: parent
                        spacing: 6
                        Rectangle {
                            width: 7
                            height: 7
                            radius: 3.5
                            anchors.verticalCenter: parent.verticalCenter
                            color: Admin.running ? window.theme.success : window.theme.textDim
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: Admin.running ? qsTr("Running") : qsTr("Stopped")
                            color: Admin.running ? window.theme.success : window.theme.textMuted
                            font.pixelSize: 11
                            font.bold: true
                        }
                    }
                }

                Item { Layout.preferredHeight: 8 }

                Repeater {
                    model: [qsTr("Service"), qsTr("Library"), qsTr("Channels"), qsTr("Users"), qsTr("Settings")]
                    ActionButton {
                        required property string modelData
                        required property int index
                        Layout.fillWidth: true
                        Layout.preferredHeight: 46
                        alignLeft: true
                        kind: window.currentPage === index ? "selected" : "quiet"
                        text: modelData
                        glyph: ["server", "folder", "live", "people", "settings"][index]
                        onClicked: {
                            window.currentPage = index
                            if (index === 2)
                                Admin.refreshChannels()
                        }
                    }
                }

                Item { Layout.fillHeight: true }

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: Admin.listenInfo
                    color: window.theme.textDim
                    font.pixelSize: 10
                }
            }

            Rectangle {
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                width: 1
                color: window.theme.border
            }
        }

        // ── Content ──────────────────────────────────────────────────
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 78
                color: window.theme.bg
                Label {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 28
                    text: [
                            qsTr("Service"),
                            qsTr("Library"),
                            qsTr("Live channels"),
                            qsTr("Users"),
                            qsTr("Settings")
                          ][window.currentPage]
                    color: window.theme.text
                    font.pixelSize: 26
                    font.bold: true
                }
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: window.theme.border
                }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: 24
                currentIndex: window.currentPage

                // Service
                ColumnLayout {
                    spacing: 22
                    Item {
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.min(266, window.height * 0.30)
                        clip: true
                        Image {
                            anchors.fill: parent
                            source: "theme/Dusk.svg"
                            fillMode: Image.PreserveAspectCrop
                        }
                        Rectangle {
                            anchors.fill: parent
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0; color: "#f0111226" }
                                GradientStop { position: 1; color: "transparent" }
                            }
                        }
                        Column {
                            x: 30
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 14
                            Label {
                                text: Admin.running ? qsTr("Server is running") : qsTr("Server is stopped")
                                font.pixelSize: 28
                                font.weight: Font.DemiBold
                            }
                            Label {
                                text: Admin.running ? Admin.listenInfo : qsTr("Start the server to let people sign in.")
                                color: "white"
                            }
                            ActionButton {
                                objectName: "toggleService"
                                glyph: Admin.running ? "stop" : "play"
                                text: Admin.running ? qsTr("Stop server") : qsTr("Start server")
                                kind: Admin.running ? "danger" : "primary"
                                onClicked: Admin.running ? Admin.stop() : Admin.start()
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 16
                        Repeater {
                            model: [qsTr("Connections"), qsTr("Channels"), qsTr("Registered users")]
                            Rectangle {
                                required property string modelData
                                required property int index
                                Layout.fillWidth: true
                                Layout.preferredHeight: 114
                                radius: window.theme.radius
                                color: window.theme.surface
                                Column {
                                    x: 20
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 9
                                    Label { text: modelData; color: window.theme.textMuted }
                                    Label {
                                        text: Admin.running ? [Admin.connectionCount, Admin.channels.length,
                                                               Admin.onlineUsers.length][index] : "-"
                                        font.pixelSize: 29
                                        font.weight: Font.DemiBold
                                    }
                                }
                                Glyph {
                                    x: parent.width - 46
                                    y: 23
                                    name: ["server", "live", "people"][index]
                                    color: window.theme.accent
                                }
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.margins: 6
                        spacing: 16
                        Glyph { name: "folder"; color: window.theme.textMuted; size: 24 }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Label { text: qsTr("Shared library"); font.weight: Font.DemiBold }
                            Label {
                                Layout.fillWidth: true
                                text: Admin.hostedFolder || qsTr("Optional. Choose a folder to share files.")
                                textFormat: Text.PlainText
                                elide: Text.ElideMiddle
                                color: window.theme.textMuted
                            }
                        }
                        ActionButton { text: qsTr("Choose folder"); onClicked: folderDialog.open() }
                    }
                    Item { Layout.fillHeight: true }
                }

                // 1 — Library
                ColumnLayout {
                    spacing: 16

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("Clients browse and play media from this folder. Your choice is saved and restored next time you open the server.")
                        color: window.theme.textMuted
                        font.pixelSize: 13
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 120
                        radius: window.theme.radius
                        color: window.theme.surface
                        border.color: window.theme.border
                        border.width: 1

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 18
                            spacing: 12

                            Label {
                                text: qsTr("Hosted folder")
                                color: window.theme.text
                                font.pixelSize: 14
                                font.bold: true
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 40
                                    radius: window.theme.radiusSm
                                    color: window.theme.surfaceAlt
                                    border.color: window.theme.border
                                    border.width: 1
                                    Label {
                                        anchors.fill: parent
                                        anchors.margins: 12
                                        verticalAlignment: Text.AlignVCenter
                                        elide: Text.ElideMiddle
                                        text: Admin.hostedFolder.length
                                              ? Admin.hostedFolder
                                              : qsTr("No folder selected")
                                        color: Admin.hostedFolder.length
                                               ? window.theme.text
                                               : window.theme.textDim
                                        font.pixelSize: 13
                                    }
                                }

                                ActionButton {
                                    text: qsTr("Browse")
                                    kind: "primary"
                                    glyph: "folder"
                                    onClicked: folderDialog.open()
                                }
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }
                }

                // 2 — Channels
                ColumnLayout {
                    spacing: 16

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: qsTr("Live IPTV channels. Preview status at a glance — create or edit in the dialog.")
                            color: window.theme.textMuted
                            font.pixelSize: 13
                        }
                        ActionButton {
                            text: qsTr("Refresh")
                            onClicked: Admin.refreshChannels()
                        }
                        ActionButton {
                            objectName: "addChannel"
                            text: qsTr("Add channel")
                            kind: "primary"
                            glyph: "plus"
                            onClicked: channelEditor.openCreate()
                        }
                    }

                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 12
                        model: Admin.channels

                        delegate: Rectangle {
                            id: chDelegate
                            required property var modelData
                            width: ListView.view.width
                            height: chInner.implicitHeight + 28
                            radius: window.theme.radius
                            color: window.theme.surface
                            border.color: chDelegate.modelData.running
                                          ? window.theme.success : window.theme.border
                            border.width: 1

                            ColumnLayout {
                                id: chInner
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 16
                                spacing: 10

                                // Title row — channel name as hero
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 12
                                    Label {
                                        Layout.fillWidth: true
                                        text: chDelegate.modelData.name || qsTr("Channel")
                                        color: window.theme.text
                                        font.pixelSize: 22
                                        font.bold: true
                                        elide: Text.ElideRight
                                    }
                                    Rectangle {
                                        width: liveLbl.implicitWidth + 16
                                        height: 26
                                        radius: 13
                                        color: chDelegate.modelData.running
                                               ? window.theme.successSoft : window.theme.surfaceAlt
                                        border.color: chDelegate.modelData.running
                                                      ? window.theme.success : window.theme.border
                                        border.width: 1
                                        Label {
                                            id: liveLbl
                                            anchors.centerIn: parent
                                            text: chDelegate.modelData.running ? qsTr("LIVE") : qsTr("OFF")
                                            color: chDelegate.modelData.running
                                                   ? window.theme.success : window.theme.textDim
                                            font.pixelSize: 11
                                            font.bold: true
                                        }
                                    }
                                }

                                // Status line — title-style meta
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 18
                                    Label {
                                        text: qsTr("%1 visitors")
                                              .arg(chDelegate.modelData.viewers || 0)
                                        color: window.theme.text
                                        font.pixelSize: 14
                                        font.bold: true
                                    }
                                    Label {
                                        text: "·"
                                        color: window.theme.textDim
                                    }
                                    Label {
                                        text: qsTr("%1 kbps")
                                              .arg(chDelegate.modelData.currentBandwidthKbps
                                                   || chDelegate.modelData.bitrateKbps
                                                   || Admin.defaultChannelBitrateKbps)
                                        color: window.theme.text
                                        font.pixelSize: 14
                                        font.bold: true
                                    }
                                    Label {
                                        text: "·"
                                        color: window.theme.textDim
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: {
                                            const v = chDelegate.modelData.videoLabel || "—"
                                            const a = chDelegate.modelData.audioLabel || "—"
                                            return (chDelegate.modelData.status ? chDelegate.modelData.status + " · " : "") + qsTr("Video %1 · Audio %2").arg(v).arg(a)
                                        }
                                        color: window.theme.textMuted
                                        font.pixelSize: 13
                                        elide: Text.ElideRight
                                    }
                                }

                                RowLayout {
                                    spacing: 8
                                    ActionButton {
                                        text: chDelegate.modelData.running ? qsTr("Stop") : qsTr("Start")
                                        enabled: Admin.running
                                        onClicked: {
                                            if (chDelegate.modelData.running)
                                                Admin.stopChannel(chDelegate.modelData.id)
                                            else
                                                Admin.startChannel(chDelegate.modelData.id)
                                        }
                                    }
                                    ActionButton {
                                        text: qsTr("Edit")
                                        onClicked: channelEditor.openEdit(chDelegate.modelData)
                                    }
                                    Item { Layout.fillWidth: true }
                                    ActionButton {
                                        text: qsTr("Remove")
                                        onClicked: Admin.removeChannel(chDelegate.modelData.id)
                                    }
                                }
                            }
                        }
                    }

                    Label {
                        visible: Admin.channels.length === 0
                        Layout.alignment: Qt.AlignHCenter
                        text: Admin.running
                              ? qsTr("No channels yet — press Add channel.")
                              : qsTr("Add channels now. Publishing starts with the server.")
                        color: window.theme.textDim
                        font.pixelSize: 13
                    }
                }

                // 3 — Users
                ColumnLayout {
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: Admin.autoAccept ? qsTr("New users can sign in immediately.")
                                                   : qsTr("New accounts need your approval before sign-in.")
                            wrapMode: Text.Wrap
                            color: window.theme.textMuted
                        }
                        Toggle {
                            objectName: "autoAccept"
                            text: qsTr("Auto-accept new users")
                            checked: Admin.autoAccept
                            onToggled: Admin.autoAccept = checked
                        }
                    }

                    Field {
                        id: userSearch
                        glyph: "search"
                        Layout.fillWidth: true
                        placeholderText: qsTr("Search by name or username…")
                        color: window.theme.text
                        background: Rectangle {
                            radius: window.theme.radiusSm
                            color: window.theme.surfaceAlt
                            border.color: window.theme.border
                            border.width: 1
                        }
                    }

                    ListView {
                        id: usersList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 6
                        model: Admin.onlineUsers

                        delegate: Rectangle {
                            id: userDelegate
                            required property var modelData
                            required property int index
                            readonly property string displayName: String(modelData.name || "")
                            readonly property string userName: String(modelData.username || "")
                            readonly property bool isOnline: !!modelData.online
                            readonly property var avatarColors: ["#3B82F6", "#14B8A6", "#8B5CF6", "#F59E0B", "#EF4444"]
                            width: ListView.view.width
                            height: window.userMatches(modelData, userSearch.text) ? 56 : 0
                            visible: height > 0
                            radius: window.theme.radiusSm
                            color: window.theme.surface
                            border.color: window.theme.border
                            border.width: 1

                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 12
                                Rectangle {
                                    Layout.preferredWidth: 36
                                    Layout.preferredHeight: 36
                                    radius: 18
                                    color: userDelegate.avatarColors[userDelegate.index % userDelegate.avatarColors.length]
                                    Text {
                                        anchors.centerIn: parent
                                        text: window.userInitials(userDelegate.displayName)
                                        color: "white"
                                        font.bold: true
                                        font.pixelSize: 12
                                    }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label {
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        text: userDelegate.displayName
                                        color: window.theme.text
                                        font.pixelSize: 14
                                        font.bold: true
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        text: userDelegate.userName.length
                                              ? ("@" + userDelegate.userName)
                                              : qsTr("Registered user")
                                        color: window.theme.textMuted
                                        font.pixelSize: 11
                                    }
                                }
                                Rectangle {
                                    visible: !!userDelegate.modelData.approved
                                    Layout.preferredHeight: 22
                                    Layout.preferredWidth: statusLabel.implicitWidth + 16
                                    radius: 11
                                    color: userDelegate.isOnline ? window.theme.successSoft : window.theme.surfaceAlt
                                    border.color: userDelegate.isOnline ? window.theme.success : window.theme.border
                                    border.width: 1
                                    Label {
                                        id: statusLabel
                                        anchors.centerIn: parent
                                        text: userDelegate.isOnline ? qsTr("Online") : qsTr("Offline")
                                        color: userDelegate.isOnline ? window.theme.success : window.theme.textDim
                                        font.pixelSize: 10
                                        font.bold: true
                                    }
                                }
                                ActionButton {
                                    visible: !userDelegate.modelData.approved
                                    kind: "primary"
                                    implicitHeight: 34
                                    text: qsTr("Approve")
                                    onClicked: Admin.approveUser(userDelegate.modelData.id)
                                }
                                ActionButton {
                                    text: qsTr("Reset password")
                                    implicitHeight: 34
                                    onClicked: {
                                        resetDialog.userId = userDelegate.modelData.id
                                        resetDialog.account = userDelegate.userName
                                        resetDialog.open()
                                    }
                                }
                            }
                        }
                    }

                    Label {
                        visible: Admin.onlineUsers.length === 0
                        text: Admin.running
                              ? qsTr("No registered users yet.")
                              : qsTr("Start the service to load the user directory.")
                        color: window.theme.textDim
                        font.pixelSize: 12
                    }
                }

                // 4 — Settings
                ScrollView {
                    id: settingsView
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    ColumnLayout {
                        width: settingsView.availableWidth
                        spacing: 18
                        RowLayout {
                            Layout.fillWidth: true
                            Toggle { text: qsTr("Dark theme"); checked: Shell.darkMode; onToggled: Shell.darkMode = checked }
                            Item { Layout.fillWidth: true }
                            ActionButton {
                                objectName: "openDatabase"
                                glyph: "server"
                                text: qsTr("Database settings")
                                onClicked: databaseDialog.open()
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: qsTr("Delivery and default bitrates. Saved automatically and sent to clients on login.")
                            color: window.theme.textMuted
                            font.pixelSize: 13
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: settingsCol.implicitHeight + 36
                            radius: window.theme.radius
                            color: window.theme.surface
                            border.color: window.theme.border
                            border.width: 1

                            ColumnLayout {
                                id: settingsCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 18
                                spacing: 14

                                Label {
                                    text: qsTr("Delivery mode")
                                    color: window.theme.text
                                    font.pixelSize: 14
                                    font.bold: true
                                }
                                ChoiceBox {
                                    Layout.fillWidth: true
                                    objectName: "deliveryMode"
                                    Accessible.name: qsTr("Delivery mode")
                                    model: Admin.transportModeLabels
                                    currentIndex: Admin.transportMode
                                    onActivated: index => Admin.transportMode = index
                                }
                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: Admin.transportMode === 1
                                          ? qsTr("Pause channel processing with no viewers. Each viewer receives a separate WebRTC stream.")
                                          : qsTr("Keep channels active. Each viewer receives a separate WebRTC stream.")
                                    color: window.theme.textMuted
                                    font.pixelSize: 12
                                }

                                Label {
                                    Layout.topMargin: 8
                                    text: qsTr("Default channel bitrate")
                                    color: window.theme.text
                                    font.pixelSize: 14
                                    font.bold: true
                                }
                                Label {
                                    text: qsTr("%1 kbps").arg(Admin.defaultChannelBitrateKbps)
                                    color: window.theme.textMuted
                                    font.pixelSize: 12
                                }
                                ValueSlider {
                                    Layout.fillWidth: true
                                    from: 200
                                    to: 4000
                                    stepSize: 50
                                    Accessible.name: qsTr("Default channel bitrate")
                                    value: Admin.defaultChannelBitrateKbps
                                    onMoved: Admin.defaultChannelBitrateKbps = Math.round(value)
                                }

                                Label {
                                    Layout.topMargin: 8
                                    text: qsTr("1:1 call bitrate")
                                    color: window.theme.text
                                    font.pixelSize: 14
                                    font.bold: true
                                }
                                Label {
                                    text: qsTr("%1 kbps").arg(Admin.defaultCallBitrateKbps)
                                    color: window.theme.textMuted
                                    font.pixelSize: 12
                                }
                                ValueSlider {
                                    Layout.fillWidth: true
                                    from: 200
                                    to: 4000
                                    stepSize: 50
                                    Accessible.name: qsTr("Call bitrate")
                                    value: Admin.defaultCallBitrateKbps
                                    onMoved: Admin.defaultCallBitrateKbps = Math.round(value)
                                }

                                Label {
                                    Layout.topMargin: 8
                                    text: qsTr("Meeting bitrate")
                                    color: window.theme.text
                                    font.pixelSize: 14
                                    font.bold: true
                                }
                                Label {
                                    text: qsTr("%1 kbps").arg(Admin.defaultMeetingBitrateKbps)
                                    color: window.theme.textMuted
                                    font.pixelSize: 12
                                }
                                ValueSlider {
                                    Layout.fillWidth: true
                                    from: 200
                                    to: 4000
                                    stepSize: 50
                                    Accessible.name: qsTr("Meeting bitrate")
                                    value: Admin.defaultMeetingBitrateKbps
                                    onMoved: Admin.defaultMeetingBitrateKbps = Math.round(value)
                                }

                                Label {
                                    Layout.topMargin: 8
                                    text: qsTr("Show window hotkey")
                                    color: window.theme.text
                                    font.pixelSize: 14
                                    font.bold: true
                                }
                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: qsTr("Global shortcut to bring the server window back from the tray.")
                                    color: window.theme.textMuted
                                    font.pixelSize: 12
                                }
                                Field {
                                    Layout.fillWidth: true
                                    text: Shell.showHotkey
                                    placeholderText: qsTr("e.g. Ctrl+Shift+S")
                                    color: window.theme.text
                                    onEditingFinished: Shell.showHotkey = text.trim()
                                    background: Rectangle {
                                        radius: window.theme.radiusSm
                                        color: window.theme.surfaceAlt
                                        border.color: window.theme.border
                                        border.width: 1
                                    }
                                }
                            }
                        }

                    }
                }
            }
        }
    }

    Dialog {
        id: channelEditor
        objectName: "channelEditor"
        property string editId: ""
        readonly property bool network: sourceType.currentIndex === 1
        readonly property var formats: ["", "mpegts", "sdp", "mov", "flv", "hls"]
        property var videos: []
        property var audios: []
        property bool analyzing: false
        function clearTracks() {
            videos = []
            audios = []
            feedStatus.text = qsTr("Analyze the feed to choose tracks.")
        }
        Connections {
            target: Admin
            function onFeedAnalyzed(location, format, info) {
                channelEditor.analyzing = false
                if (location !== address.text || format !== channelEditor.formats[demux.currentIndex]) return
                const tracks = info.tracks || []
                const chosenVideo = channelEditor.videos[videoBox.currentIndex - 1]
                const chosenAudio = channelEditor.audios[audioBox.currentIndex - 1]
                channelEditor.videos = tracks.filter(t => t.video && t.supported)
                channelEditor.audios = tracks.filter(t => !t.video && t.supported)
                videoBox.currentIndex = Math.max(chosenVideo ? 0 : Math.min(1, channelEditor.videos.length),
                    channelEditor.videos.findIndex(t => chosenVideo && t.index === chosenVideo.index) + 1)
                audioBox.currentIndex = Math.max(chosenAudio ? 0 : Math.min(1, channelEditor.audios.length),
                    channelEditor.audios.findIndex(t => chosenAudio && t.index === chosenAudio.index) + 1)
                feedStatus.text = info.error || qsTr("%1 · %2 video · %3 audio · %4 unsupported")
                    .arg(info.format).arg(channelEditor.videos.length).arg(channelEditor.audios.length)
                    .arg(tracks.filter(t => !t.supported).length)
            }
        }
        property bool isEdit: editId.length > 0

        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        title: isEdit ? qsTr("Edit channel") : qsTr("Create channel")
        width: Math.min(558, window.width - 48)
        padding: 20

        background: Rectangle {
            radius: window.theme.radius
            color: window.theme.surface
            border.color: window.theme.border
            border.width: 1
        }

        Overlay.modal: Rectangle {
            color: "#99000000"
        }

        function openCreate() {
            editId = ""
            sourceType.currentIndex = 0
            address.clear()
            demux.currentIndex = 0
            clearTracks()
            nameField.text = ""
            Admin.refreshSources()
            videoBox.currentIndex = 0
            audioBox.currentIndex = 0
            bitrateSlider.value = Admin.defaultChannelBitrateKbps
            open()
            nameField.forceActiveFocus()
        }

        function openEdit(row) {
            editId = row.id || ""
            nameField.text = row.name || ""
            sourceType.currentIndex = row.url ? 1 : 0
            if (row.url) {
                address.text = row.url
                demux.currentIndex = Math.max(0, formats.indexOf(row.format))
                videos = row.videoTrack >= 0 ? [{index: row.videoTrack, label: row.videoLabel}] : []
                audios = row.audioTrack >= 0 ? [{index: row.audioTrack, label: row.audioLabel}] : []
                videoBox.currentIndex = videos.length
                audioBox.currentIndex = audios.length
                feedStatus.text = qsTr("Saved tracks. Analyze to refresh.")
            } else {
                Admin.refreshSources()
                videoBox.currentIndex = Admin.videoSourceIndexForLocation(row.videoLocation || "")
                audioBox.currentIndex = Admin.audioSourceIndexForLocation(row.audioLocation || "")
            }
            bitrateSlider.value = row.bitrateKbps || Admin.defaultChannelBitrateKbps
            open()
            nameField.forceActiveFocus()
        }

        function save() {
            const name = nameField.text.trim()
            if (name.length === 0)
                return
            if (network) {
                const v = videos[videoBox.currentIndex - 1]
                const a = audios[audioBox.currentIndex - 1]
                if (Admin.saveFeed(editId, name, address.text, formats[demux.currentIndex],
                                   v ? v.index : -1, a ? a.index : -1, Math.round(bitrateSlider.value))) close()
                return
            }
            const ok = isEdit
                       ? Admin.updateChannel(editId, name, videoBox.currentIndex,
                                             audioBox.currentIndex, Math.round(bitrateSlider.value))
                       : Admin.addChannel(name, videoBox.currentIndex, audioBox.currentIndex,
                                          Math.round(bitrateSlider.value))
            if (ok)
                close()
        }

        contentItem: ColumnLayout {
            spacing: window.theme.gapSm
            ChoiceBox {
                id: sourceType
                objectName: "sourceType"
                Layout.fillWidth: true
                model: [qsTr("Camera, screen or microphone"), qsTr("Network stream")]
                onActivated: {
                    if (currentIndex === 0 && !Admin.videoSourceLabels.length) Admin.refreshSources()
                    videoBox.currentIndex = 0
                    audioBox.currentIndex = 0
                }
            }
            Field {
                id: address
                objectName: "feedUrl"
                Layout.fillWidth: true
                visible: channelEditor.network
                placeholderText: qsTr("udp://239.1.1.1:5000, RTSP, HTTP or .sdp path")
                onTextEdited: channelEditor.clearTracks()
            }
            RowLayout {
                visible: channelEditor.network
                Layout.fillWidth: true
                ChoiceBox {
                    id: demux
                    Layout.fillWidth: true
                    model: [qsTr("Auto detect"), "MPEG-TS", "SDP / RTP", "MP4 / ISO BMFF", "FLV", "HLS"]
                    onActivated: channelEditor.clearTracks()
                }
                ActionButton {
                    objectName: "analyzeFeed"
                    enabled: !!address.text.trim() && !channelEditor.analyzing
                    text: channelEditor.analyzing ? qsTr("Analyzing…") : qsTr("Analyze")
                    glyph: "search"
                    onClicked: {
                        channelEditor.analyzing = true
                        Admin.analyzeFeed(address.text, channelEditor.formats[demux.currentIndex])
                    }
                }
            }
            Label {
                id: feedStatus
                Layout.fillWidth: true
                visible: channelEditor.network
                textFormat: Text.PlainText
                color: window.theme.textMuted
                wrapMode: Text.Wrap
                font.pixelSize: 12
            }
            Label {
                visible: !channelEditor.network
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: Admin.audioSourceLabels.length < 2 && Admin.videoSourceLabels.length < 2
                    ? qsTr("No capture sources found. Connect a device and refresh the list.")
                    : Admin.audioSourceLabels.length < 2
                    ? qsTr("No audio inputs found. You can create a video-only channel.")
                    : Admin.videoSourceLabels.length < 2
                    ? qsTr("No video inputs found. You can create an audio-only channel.")
                    : qsTr("Choose a video source, an audio source, or both.")
                color: window.theme.textMuted
                font.pixelSize: 12
            }

            Field {
                id: nameField
                Layout.fillWidth: true
                placeholderText: qsTr("Channel name")
                color: window.theme.text
                background: Rectangle {
                    radius: window.theme.radiusSm
                    color: window.theme.surfaceAlt
                    border.color: window.theme.border
                    border.width: 1
                }
            }

            Label {
                text: qsTr("Video source")
                color: window.theme.textMuted
                font.pixelSize: 11
            }
            ChoiceBox {
                id: videoBox
                Accessible.name: qsTr("Video source")
                enabled: count > 1
                Layout.fillWidth: true
                model: channelEditor.network ? [qsTr("No video")].concat(channelEditor.videos.map(t => t.label)) : Admin.videoSourceLabels
            }

            Label {
                text: channelEditor.network ? qsTr("Audio track") : qsTr("Audio source (mic or system output)")
                color: window.theme.textMuted
                font.pixelSize: 11
            }
            ChoiceBox {
                id: audioBox
                Accessible.name: qsTr("Audio source")
                enabled: count > 1
                Layout.fillWidth: true
                model: channelEditor.network ? [qsTr("No audio")].concat(channelEditor.audios.map(t => t.label)) : Admin.audioSourceLabels
            }

            Label {
                text: qsTr("Bitrate: %1 kbps").arg(Math.round(bitrateSlider.value))
                color: window.theme.textMuted
                font.pixelSize: 11
            }
            ValueSlider {
                id: bitrateSlider
                Accessible.name: qsTr("Channel bitrate")
                Layout.fillWidth: true
                from: 200
                to: 4000
                stepSize: 50
                value: Admin.defaultChannelBitrateKbps
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                ActionButton {
                    objectName: "refreshDevices"
                    visible: !channelEditor.network
                    text: qsTr("Refresh devices")
                    onClicked: {
                        Admin.refreshSources()
                    }
                }
                Item { Layout.fillWidth: true }
                ActionButton {
                    text: qsTr("Cancel")
                    onClicked: channelEditor.close()
                }
                ActionButton {
                    text: channelEditor.isEdit ? qsTr("Save") : qsTr("Create")
                    enabled: !channelEditor.analyzing && nameField.text.trim().length > 0
                             && (videoBox.currentIndex > 0 || audioBox.currentIndex > 0)
                    onClicked: channelEditor.save()
                }
            }
        }
    }

    Rectangle {
        id: toast
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.margins: 24
        width: Math.min(toastLabel.implicitWidth + 72, parent.width - 48)
        height: 48
        radius: 10
        color: window.theme.dangerSoft
        border.color: window.theme.danger
        border.width: 1
        visible: opacity > 0
        opacity: 0
        z: 100

        function show(message, isError) {
            toastLabel.text = message
            color = isError ? window.theme.dangerSoft : window.theme.successSoft
            border.color = isError ? window.theme.danger : window.theme.success
            opacity = 1
            hideTimer.restart()
        }

        Label {
            id: toastLabel
            anchors.fill: parent
            anchors.margins: 14
            color: window.theme.text
            font.pixelSize: 13
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignHCenter
        }

        Timer {
            id: hideTimer
            interval: 4500
            onTriggered: toast.opacity = 0
        }
        Behavior on opacity { NumberAnimation { duration: 180 } }
    }
}
