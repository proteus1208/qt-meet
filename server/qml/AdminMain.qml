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
    readonly property bool nativeCaption: Qt.platform.os === "windows"
    flags: Qt.Window | Qt.WindowSystemMenuHint | Qt.WindowMinMaxButtonsHint | Qt.WindowCloseButtonHint
           | (nativeCaption ? Qt.FramelessWindowHint : 0)
    header: DesktopHeader { host: window; admin: true; visible: window.nativeCaption }
    width: 1120
    height: 740
    minimumWidth: 490
    minimumHeight: 460
    visible: true
    title: qsTr("QtMeet Server")
    DatabaseDialog { id: databaseDialog }
    ActivityDialog { id: activityDialog }
    Dialog {
        id: portsDialog
        objectName: "portsDialog"
        modal: true
        anchors.centerIn: Overlay.overlay
        title: qsTr("Server ports")
        padding: 22
        width: 416
        background: PanelSurface { radius: window.theme.radius; color: window.theme.surface; border.color: window.theme.border }
        onOpened: {
            const values = Admin.ports()
            for (let i=0; i<4; ++i) portFields.itemAt(i).editor.text = String(values[i])
            portError.text = ""
        }
        contentItem: ColumnLayout {
            spacing: window.theme.gap
            Repeater {
                id: portFields
                model: [qsTr("Signaling · TCP"), qsTr("Media · HTTP"), qsTr("First media port · UDP"), qsTr("Last media port · UDP")]
                delegate: RowLayout {
                    required property string modelData
                    property alias editor: field
                    Layout.fillWidth: true
                    Label { text: parent.modelData; color: window.theme.text; Layout.fillWidth: true }
                    Field {
                        id: field
                        Layout.preferredWidth: 115
                        enabled: !Admin.running
                        validator: IntValidator { bottom: 1; top: 65535 }
                        Accessible.name: parent.modelData
                    }
                }
            }
            Label {
                id: portError
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                visible: text.length > 0
                color: window.theme.danger
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: window.theme.textMuted
                text: Admin.running ? qsTr("Stop the service to edit these ports.") :
                    qsTr("Changes apply on the next start. Clients connect using the signaling port.")
            }
            RowLayout {
                Item { Layout.fillWidth: true }
                ActionButton { text: qsTr("Close"); kind: "quiet"; onClicked: portsDialog.close() }
                ActionButton {
                    text: qsTr("Save ports")
                    enabled: !Admin.running
                    onClicked: {
                        const val = i => Number(portFields.itemAt(i).editor.text)
                        portError.text = Admin.configurePorts(val(0),val(1),val(2),val(3))
                        if (!portError.text) portsDialog.close()
                    }
                }
            }
        }
    }
    color: theme.bg

    readonly property Theme theme: Theme {}
    property int currentPage: 0
    readonly property bool narrow: width < 970
    readonly property var pages: [qsTr("Service"), qsTr("Library"), qsTr("Live streams"), qsTr("Users"),
        qsTr("Settings"), qsTr("Automations"), qsTr("Audit"), qsTr("Plans & gifts"), qsTr("Groups & channels"), qsTr("Messages")]
    function messageUser(id) {
        currentPage = 9
        direct.selectPeer(id)
    }
    function resetUser(user) {
        resetDialog.userId = user.id
        resetDialog.account = user.username
        resetDialog.open()
    }
    PermissionsDialog { id: permissions }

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
        padding: window.theme.inset
        property var userId
        property string account
        onClosed: { password.clear(); confirmPassword.clear() }
        onOpened: password.forceActiveFocus()
        background: PanelSurface { radius: window.theme.radius; color: window.theme.surface; border.color: window.theme.border }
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
    ManageWallet { id: wallet }
    AllowanceDialog { id: allowances; onClosed:plans.sync() }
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
            Layout.preferredWidth: window.narrow ? 72 : 218
            Layout.fillHeight: true
            color: window.theme.surface
            border.color: window.theme.border
            border.width: 0

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: window.narrow ? 12 : window.theme.gapLg
                spacing: window.height < 600 ? 3 : 7

                Brand { visible: !window.nativeCaption && !window.narrow && window.height > 680; Layout.margins: 9 }
                Label {
                    visible: !window.nativeCaption && !window.narrow && window.height > 680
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
                            visible: !window.narrow
                            text: Admin.running ? qsTr("Running") : qsTr("Stopped")
                            color: Admin.running ? window.theme.success : window.theme.textMuted
                            font.pixelSize: 11
                            font.bold: true
                        }
                    }
                }

                Item { Layout.preferredHeight: 8 }

                Repeater {
                    model: [0,1,2,3,8,9,7,5,6,4]
                    ActionButton {
                        required property int modelData
                        Layout.fillWidth: true
                        Layout.preferredHeight: window.height < 535 ? 29 : window.height < 685 ? 35 : 42
                        alignLeft: !window.narrow
                        font.pixelSize: 13
                        kind: window.currentPage === modelData ? "selected" : "quiet"
                        text: window.narrow ? "" : window.pages[modelData]
                        hint: window.narrow ? window.pages[modelData] : ""
                        glyph: ["server", "folder", "live", "people", "settings", "bolt", "search", "gift", "announce", "chat"][modelData]
                        onClicked: {
                            window.currentPage = modelData
                            if (modelData === 2)
                                Admin.refreshChannels()
                        }
                    }
                }

                Item { Layout.fillHeight: true }

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    visible: !window.narrow && window.height >= 600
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
                Layout.preferredHeight: 59
                color: window.theme.bg
                ActionButton {
                    anchors.right: parent.right
                    anchors.rightMargin: window.narrow ? 12 : 24
                    anchors.verticalCenter: parent.verticalCenter
                    objectName: "postNews"
                    text: qsTr("Post news")
                    glyph: "announce"
                    kind: "primary"
                    hint: qsTr("Publish a message to everyone in Admin news")
                    onClicked: newsDialog.open()
                }
                Label {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 28
                    text: window.pages[window.currentPage]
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

            Flickable {
                id: viewport
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                Layout.minimumHeight: 0
                Layout.margins: window.narrow ? 10 : window.theme.gapLg
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                contentWidth: Math.max(716,width)
                contentHeight: Math.max(468,height)
                ScrollBar.horizontal: ScrollBar {}
                ScrollBar.vertical: ScrollBar {}
                Connections {
                    target: window
                    function onCurrentPageChanged() { viewport.contentX = 0; viewport.contentY = 0 }
                }
                StackLayout {
                width: viewport.contentWidth
                height: viewport.contentHeight
                currentIndex: window.currentPage

                // Service
                ColumnLayout {
                    spacing: 12
                    Item {
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.min(196, Math.max(144, window.height * 0.22))
                        clip: true
                        Rectangle {
                            anchors.fill: parent
                            radius: 16
                            border.color: "#215374"
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0; color: "#071b34" }
                                GradientStop { position: 1; color: "#073450" }
                            }
                            Canvas {
                                anchors.fill: parent
                                anchors.margins: 4
                                onPaint: {
                                    const c=getContext("2d")
                                    c.clearRect(0,0,width,height)
                                    const brush=c.createLinearGradient(width*.27,0,width,0)
                                    brush.addColorStop(0,"#0000b8ff")
                                    brush.addColorStop(.72,"#16e6ef")
                                    brush.addColorStop(1,"#0385ba")
                                    c.strokeStyle=brush
                                    for (let i=0;i<19;i++) {
                                        c.lineWidth = i===0 ? 2.3 : 0.8
                                        c.globalAlpha = i===0 ? 1 : .59-i*.023
                                        c.beginPath()
                                        c.moveTo(width*.24,height*.85)
                                        c.bezierCurveTo(width*.49,height*(-.28+i*.043),width*.51,height*(1.71-i*.06),width*.71,height*(.36+i*.017))
                                        c.bezierCurveTo(width*.84,height*(-.38+i*.047),width*.84,height*(.72-i*.03),width*.995,height*(.32+i*.012))
                                        c.stroke()
                                    }
                                }
                            }
                        }
                        Column {
                            x: 30
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 10
                            Label {
                                color: "white"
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
                        spacing: window.theme.gapLg
                        Repeater {
                            model: [qsTr("Connections"), qsTr("Channels"), qsTr("Registered users")]
                            Rectangle {
                                required property string modelData
                                required property int index
                                Layout.fillWidth: true
                                Layout.preferredHeight: window.height < 690 ? 78 : 92
                                radius: window.theme.radius
                                color: window.theme.surface
                                border.color: window.theme.border
                                Column {
                                    x: 74
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 4
                                    Label { text: modelData; color: window.theme.textMuted }
                                    Label {
                                        text: Admin.running ? [Admin.connectionCount, Admin.channels.length,
                                                               Admin.onlineUsers.length][index] : "-"
                                        font.pixelSize: 29
                                        font.weight: Font.DemiBold
                                    }
                                }
                                Rectangle {
                                    x: 16
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 44; height: 44; radius: 12
                                    color: window.theme.accentSoft
                                    Glyph {
                                        anchors.centerIn: parent
                                        name: ["server", "live", "people"][index]
                                        color: window.theme.accent
                                        size: 24
                                    }
                                }
                            }
                        }
                    }
                    NetworkChart {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 124
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.margins: 6
                        spacing: window.theme.gapLg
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
                        ActionButton { objectName: "openActivity"; text: qsTr("Server activity"); kind: "selected"; onClicked: activityDialog.open() }
                        ActionButton { text: qsTr("Choose folder"); onClicked: folderDialog.open() }
                    }
                }

                // 1 — Library
                ColumnLayout {
                    spacing: window.theme.gapLg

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
                            spacing: window.theme.gap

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
                                        anchors.margins: window.theme.gap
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
                    spacing: window.theme.gapLg

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: window.theme.gap
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: qsTr("Group video and audio tracks from a single network input.")
                            color: window.theme.textMuted
                            font.pixelSize: 13
                        }
                        ActionButton {
                            text: qsTr("Refresh")
                            onClicked: Admin.refreshChannels()
                        }
                        ActionButton {
                            objectName: "addFeedGroup"
                            text: qsTr("Add endpoint")
                            glyph: "live"
                            onClicked: channelEditor.openCreate(true)
                        }
                        ActionButton {
                            objectName: "addChannel"
                            text: qsTr("Add channel")
                            kind: "primary"
                            glyph: "plus"
                            onClicked: channelEditor.openCreate(false)
                        }
                    }

                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: window.theme.gap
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
                                anchors.margins: window.theme.gapLg
                                spacing: 10

                                // Title row — channel name as hero
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: window.theme.gap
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
                                    spacing: window.theme.gapSm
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
                                        text: chDelegate.modelData.url ? qsTr("Edit group") : qsTr("Edit")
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
                    spacing: window.theme.gap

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

                    RowLayout {
                        Layout.fillWidth: true
                        Field {
                            id: userSearch
                            glyph: "search"
                            Layout.fillWidth: true
                            placeholderText: qsTr("Search by name or username…")
                        }
                    }

                    BulkUsers {
                        id:bulk
                        objectName:"bulkUsers"
                        Layout.fillWidth:true
                        rows:Admin.onlineUsers.filter(user=>window.userMatches(user,userSearch.text))
                    }
                    ListView {
                        id: usersList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 6
                        model: bulk.rows

                        delegate: Rectangle {
                            id: userDelegate
                            required property var modelData
                            required property int index
                            readonly property string displayName: String(modelData.name || "")
                            readonly property string userName: String(modelData.username || "")
                            readonly property bool isOnline: !!modelData.online
                            width: ListView.view.width
                            height: 72
                            visible: height > 0
                            radius: window.theme.radiusSm
                            readonly property bool selected:bulk.selected.includes(modelData.id)
                            color: selected ? window.theme.accentSoft : userHover.hovered ? window.theme.surfaceHover : window.theme.surface
                            border.color: selected ? window.theme.accent : window.theme.border
                            HoverHandler { id:userHover }
                            TapHandler {
                                acceptedButtons: Qt.RightButton
                                onTapped: point => userMenu.popup(userDelegate,point.position.x,point.position.y)
                            }
                            AppMenu {
                                id: userMenu
                                objectName: "userMenu-" + userDelegate.modelData.id
                                AppMenuItem {
                                    text: qsTr("Send message"); glyph: "chat"
                                    enabled: !!userDelegate.modelData.approved
                                    onTriggered: window.messageUser(userDelegate.modelData.id)
                                }
                                AppMenuItem {
                                    text: qsTr("Edit permissions"); glyph: "lock"
                                    onTriggered: permissions.edit(userDelegate.modelData)
                                }
                                AppMenuItem { text: qsTr("Manage account"); glyph: "gift"; onTriggered: wallet.showUser(userDelegate.modelData) }
                                AppMenuItem { glyph:"lock"; visible:userDelegate.width<=620; text:qsTr("Restore access"); onTriggered:Admin.moderate(userDelegate.modelData.id,0) }
                                AppMenuItem { glyph:"lock"; visible:userDelegate.width<=620; text:qsTr("Restrict for 6 hours"); onTriggered:Admin.moderate(userDelegate.modelData.id,6) }
                                AppMenuItem { glyph:"lock"; visible:userDelegate.width<=620; text:qsTr("Block indefinitely"); onTriggered:Admin.moderate(userDelegate.modelData.id,-1) }
                                AppMenuItem { text: qsTr("Reset password"); glyph: "refresh"; onTriggered: window.resetUser(userDelegate.modelData) }
                            }
                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: window.theme.gapSm
                                CheckBox {
                                    objectName:"selectUser-"+userDelegate.modelData.id
                                    checked:userDelegate.selected
                                    enabled:!bulk.busy
                                    onClicked:bulk.toggle(userDelegate.modelData.id)
                                }
                                Avatar { name: userDelegate.displayName; seed: Number(userDelegate.modelData.id); size: 42 }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label {
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        text: userDelegate.displayName
                                        font.letterSpacing:0.12
                                        color: window.theme.text
                                        font.pixelSize: 14
                                        font.bold: true
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        text: userDelegate.userName.length
                                              ? ("@" + userDelegate.userName + "  ·  " + userDelegate.modelData.roleName)
                                              : qsTr("Registered user")
                                        color: window.theme.textMuted
                                        font.pixelSize: 13
                                    }
                                }
                                ActionButton {
                                    visible:userDelegate.width>480
                                    objectName: "manageUser-"+userDelegate.modelData.id
                                    text: qsTr("Account")
                                    implicitHeight: 34
                                    kind: "selected"
                                    onClicked: wallet.showUser(userDelegate.modelData)
                                }
                                AccountAccess { visible:userDelegate.width>620; account: userDelegate.modelData }
                                Rectangle {
                                    visible: userDelegate.width>540 && !!userDelegate.modelData.approved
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
                                    visible:userDelegate.width>760
                                    objectName: "permissions-" + userDelegate.modelData.id
                                    text: qsTr("Permissions")
                                    implicitHeight: 34
                                    onClicked: permissions.edit(userDelegate.modelData)
                                }
                                ActionButton {
                                    glyph: "more"
                                    hint: qsTr("More actions")
                                    implicitHeight: 34
                                    onClicked: userMenu.popup(this,0,height + 4)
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
                                objectName:"openAllowance"; text:qsTr("Network allowance")
                                enabled:Admin.running; onClicked:allowances.open()
                            }
                            ActionButton {
                                objectName: "openPorts"
                                text: qsTr("Server ports")
                                onClicked: portsDialog.open()
                            }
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
                            text: qsTr("Streaming changes apply immediately. Stop the service to change its ports or database.")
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
                                    text: qsTr("Channel processing")
                                    color: window.theme.text
                                    font.pixelSize: 14
                                    font.bold: true
                                }
                                ChoiceBox {
                                    Layout.fillWidth: true
                                    objectName: "deliveryMode"
                                    Accessible.name: qsTr("Channel processing")
                                    model: Admin.transportModeLabels
                                    currentIndex: Admin.transportMode
                                    onActivated: index => Admin.transportMode = index
                                }
                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: Admin.transportMode === 1
                                          ? qsTr("Pause channel processing when there are no viewers.")
                                          : qsTr("Keep channels active even when there are no viewers.")
                                    color: window.theme.textMuted
                                    font.pixelSize: 12
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: multicastBox.implicitHeight + 28
                                    color: window.theme.surfaceAlt
                                    radius: window.theme.radiusSm
                                    ColumnLayout {
                                        id: multicastBox
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 14
                                        spacing: 8
                                        readonly property var stats: Admin.multicastStats
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Label {
                                                Layout.fillWidth: true
                                                text: qsTr("Multicast video on this LAN")
                                                color: window.theme.text
                                                font.pixelSize: 15
                                                font.weight: Font.DemiBold
                                            }
                                            Toggle {
                                                objectName: "multicastVideo"
                                                Accessible.name: qsTr("Enable multicast video")
                                                enabled: Admin.multicastSupported || checked
                                                checked: Admin.multicastVideo
                                                onToggled: Admin.multicastVideo = checked
                                            }
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 13
                                            color: window.theme.textMuted
                                            text: !Admin.multicastSupported ? qsTr("Encrypted multicast is unavailable in this build.")
                                                : Admin.multicastVideo
                                                ? qsTr("Share one encrypted video stream between confirmed receivers in meetings and live channels. Other viewers, voice and direct calls use WebRTC.")
                                                : qsTr("Use separate WebRTC streams. Enable multicast if your switches and routers support it.")
                                        }
                                        RowLayout {
                                            visible: Admin.multicastVideo
                                            Layout.fillWidth: true
                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 3
                                                Label { text: qsTr("Hop limit (TTL)"); color: window.theme.text; font.weight: Font.DemiBold }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: qsTr("Use 1 within a subnet. Routed subnets need multicast routing and a higher limit.")
                                                    wrapMode: Text.Wrap
                                                    color: window.theme.textMuted
                                                    font.pixelSize: 12
                                                }
                                            }
                                            SpinBox {
                                                objectName: "multicastTtl"
                                                Accessible.name: qsTr("Multicast hop limit")
                                                from: 1; to: 32
                                                value: Admin.multicastTtl
                                                onValueModified: Admin.multicastTtl = value
                                            }
                                        }
                                        Label {
                                            visible: Admin.multicastVideo && Admin.running
                                            Layout.fillWidth: true
                                            font.pixelSize: 12
                                            font.weight: Font.DemiBold
                                            wrapMode: Text.Wrap
                                            color: multicastBox.stats.error ? window.theme.danger : window.theme.accent
                                            text: multicastBox.stats.error || qsTr("%1 of %2 receivers confirmed  ·  %3 groups  ·  %4 duplicate sends saved")
                                                .arg(multicastBox.stats.ready || 0).arg(multicastBox.stats.offered || 0)
                                                .arg(multicastBox.stats.groups || 0).arg(multicastBox.stats.saved || 0)
                                        }
                                    }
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
                Automations {}
                AuditPage {}
                PlansPage { id: plans; onAllowanceRequested:allowances.open() }
                Item {
                    SpacePanel {
                        id: spaces
                        anchors.fill: parent
                        controller: Admin
                        admin: true
                        visible: Admin.running
                        onVisibleChanged: if (visible && Admin.running) Admin.spaceAction("LIST")
                    }
                    Label {
                        visible: !Admin.running
                        anchors.centerIn: parent
                        text: qsTr("Start the service to manage groups and channels.")
                        color: window.theme.textMuted
                    }
                }
                AdminChat { id: direct }
                }
            }
        }
    }
    Dialog {
        id: newsDialog
        objectName: "newsDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 60,560)
        modal: true
        padding:22
        background:PanelSurface {}
        header:Label {
            text:qsTr("Post to Admin news")
            padding:22; bottomPadding:0; font.pixelSize:21; font.weight:Font.DemiBold
        }
        onOpened:newsText.forceActiveFocus()
        contentItem: ColumnLayout {
            spacing: 14
            Label {
                Layout.fillWidth:true; wrapMode:Text.Wrap; color:window.theme.textMuted
                text: Admin.running ? qsTr("All approved users will receive this announcement.") : qsTr("Start the server to publish your announcement.")
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 160
                TextArea {
                    id: newsText
                    objectName:"newsText"
                    padding:12
                    background:Rectangle { radius:10; color:window.theme.surfaceAlt; border.color:newsText.activeFocus ? window.theme.accent:window.theme.border }
                    placeholderText: qsTr("Write an announcement…")
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                    color: window.theme.text
                }
            }
            RowLayout {
                Item { Layout.fillWidth: true }
                ActionButton { text: qsTr("Cancel"); onClicked: newsDialog.close() }
                ActionButton {
                    objectName:"publishNews"
                    text: qsTr("Publish"); kind: "primary"
                    enabled: !!newsText.text.trim() && newsText.length<=8192 && Admin.running
                    onClicked: if (Admin.postNews(newsText.text)) { newsText.clear(); newsDialog.close() }
                }
            }
        }
    }
    ChannelEditor { id: channelEditor }

    Rectangle {
        id: toast
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.margins: window.theme.inset
        width: Math.min(toastLabel.implicitWidth + 72, parent.width - 48)
        height: 48
        radius: window.theme.radiusSm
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
