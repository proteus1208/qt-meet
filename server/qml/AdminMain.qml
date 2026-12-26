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
    AppDialog {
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
                        enabled: !Admin.running && !Admin.starting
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
                    enabled: !Admin.running && !Admin.starting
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
    property int currentPage: 13
    readonly property bool narrow: width < 970
    readonly property var pages: [qsTr("Service"), qsTr("Library"), qsTr("Live streams"), qsTr("Users"),
        qsTr("Settings"), qsTr("Automations"), qsTr("Audit"), qsTr("Pricing & gifts"), qsTr("Groups & channels"), qsTr("Messages"), qsTr("Storage"), qsTr("Network usage"), qsTr("Notice board"), qsTr("Home")]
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

    AppDialog {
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
    AllowanceDialog { id: allowances; onClosed:plans.sync(); onRulesRequested:window.currentPage=11 }
    StorageDialog { id: storagePolicy; onClosed: { storagePage.refresh(); plans.sync() } }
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
                            text: Admin.starting ? qsTr("Starting…") : Admin.running ? qsTr("Running") : qsTr("Stopped")
                            color: Admin.running ? window.theme.success : window.theme.textMuted
                            font.pixelSize: 11
                            font.bold: true
                        }
                    }
                }

                ScrollView {
                    ScrollBar.vertical: ChatScrollBar {}
                    id: nav
                    Layout.rightMargin:window.narrow ? -5 : -13
                    Layout.fillWidth: true; Layout.fillHeight: true
                    clip: true; contentWidth: availableWidth
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    Column {
                        width: nav.availableWidth-(window.narrow ? 5 : 13)
                        spacing: 3
                        Repeater {
                            model: [13,3,8,9,12,1,2,10,11,7,5,6,4]
                            Column {
                                id: section
                                required property int modelData
                                width: parent.width
                                readonly property string heading: modelData===3 ? qsTr("Community") :
                                    modelData===1 ? qsTr("Media") : modelData===11 ? qsTr("Administration") : ""
                                Item {
                                    visible: !!section.heading
                                    width: parent.width
                                    height: window.narrow ? 10 : 30
                                    Label {
                                        visible: !window.narrow
                                        x: 12; y: 9
                                        text: section.heading.toUpperCase()
                                        color: window.theme.textDim
                                        font.pixelSize: 10; font.letterSpacing: 1; font.bold: true
                                    }
                                    Rectangle { visible: window.narrow; width: parent.width; y: 5; height: 1; color: window.theme.border }
                                }
                                ActionButton {
                                    readonly property int destination: section.modelData
                                    readonly property string caption: window.pages[destination]
                                    objectName: "adminNav-"+destination
                                    width: parent.width
                                    height: Math.min(42,Math.max(34,Math.floor((nav.availableHeight-(window.narrow ? 68 : 128))/13)))
                                    alignLeft: !window.narrow
                                    font.pixelSize: 13
                                    kind: (window.currentPage===0?13:window.currentPage)===destination ? "selected" : "quiet"
                                    text: window.narrow ? "" : caption
                                    hint: caption
                                    glyph: ["server","folder","live","people","settings","bolt","search","gift","announce","chat","storage","transfer","announce","home"][destination]
                                    Rectangle {
                                        visible:section.modelData===9 && direct.unread>0
                                        anchors.right:parent.right; anchors.rightMargin:window.narrow?1:10
                                        y:window.narrow?0:(parent.height-height)/2
                                        height:18; width:Math.max(18,counter.implicitWidth+10); radius:9
                                        color:window.theme.danger
                                        Label { id:counter; anchors.centerIn:parent; color:"white"; font.pixelSize:11; text:direct.unread>99?"99+":direct.unread }
                                    }
                                    Glyph {
                                        visible:section.modelData===10 && storagePage.warning
                                        anchors.right:parent.right; anchors.rightMargin:window.narrow?1:10
                                        anchors.verticalCenter:parent.verticalCenter
                                        name:"warning"; color:"#f6aa42"; size:17
                                    }
                                    onClicked: {
                                        if (destination===13) viewport.contentY=0
                                        if (destination===7) plans.tab=0
                                        window.currentPage=destination
                                        if (destination===2) Admin.refreshChannels()
                                    }
                                }
                            }
                        }
                    }
                }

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
                    visible: window.currentPage===9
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
                    text: window.pages[window.currentPage===0 ? 13 : window.currentPage]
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
                contentHeight: Math.max(window.currentPage===0 || window.currentPage===13 ? dashboard.implicitHeight : 468,height)
                ScrollBar.horizontal: ScrollBar {}
                ScrollBar.vertical: ChatScrollBar {}
                Connections {
                    target: window
                    function onCurrentPageChanged() { viewport.contentX = 0; viewport.contentY = 0 }
                }
                StackLayout {
                width: viewport.contentWidth
                height: viewport.contentHeight
                currentIndex: window.currentPage===13 ? 0 : window.currentPage

                // Service and analytics share a single scroll surface.
                ColumnLayout {
                    id:dashboard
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
                                text: Admin.starting ? qsTr("Starting server…") : Admin.running ? qsTr("Server is running") : qsTr("Server is stopped")
                                font.pixelSize: 28
                                font.weight: Font.DemiBold
                            }
                            Label {
                                text: Admin.starting ? qsTr("Preparing the database and live services") : Admin.running ? Admin.listenInfo : qsTr("Start the server to let people sign in.")
                                color: "white"
                            }
                            ActionButton {
                                objectName: "toggleService"
                                enabled: !Admin.starting
                                implicitWidth:Admin.starting?150:142
                                leftPadding:Admin.starting?38:12
                                BusyIndicator { visible:Admin.starting; running:visible; width:25; height:25; x:7; anchors.verticalCenter:parent.verticalCenter }
                                glyph: Admin.starting ? "" : Admin.running ? "stop" : "play"
                                text: Admin.starting ? qsTr("Starting…") : Admin.running ? qsTr("Stop server") : qsTr("Start server")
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
                        Layout.preferredHeight: 220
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
                        ActionButton { objectName: "openActivity"; text: qsTr("Server activity"); kind: "selected"; onClicked: { window.currentPage=13; Qt.callLater(()=>viewport.contentY=viewport.contentHeight-viewport.height) } }
                        ActionButton { text: qsTr("Choose folder"); onClicked: folderDialog.open() }
                    }
                    ActivityDialog { id:activityDialog; Layout.fillWidth:true; Layout.preferredHeight:Math.max(560,Math.min(780,viewport.height-8)) }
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
                        id:streamTools
                        readonly property bool compact:width<725
                        Layout.fillWidth:true
                        Layout.leftMargin:5; Layout.rightMargin:5
                        spacing:8
                        ActionButton {
                            objectName:"manageStreamingServers"
                            text:qsTr("Streaming servers (%1)").arg(Admin.streamingServers.length)
                            glyph:"live"; kind:"selected"
                            onClicked:stationManager.open()
                        }
                        ActionButton {
                            glyph:"refresh"; hint:qsTr("Refresh channels"); kind:"quiet"
                            onClicked:Admin.refreshChannels()
                        }
                        Item { Layout.fillWidth:true }
                        ActionButton {
                            objectName:"addVideoFile"
                            glyph:"play"; text:streamTools.compact ? "" : qsTr("Loop video")
                            hint:qsTr("Loop video files")
                            onClicked:channelEditor.openMovie()
                        }
                        ActionButton {
                            objectName:"addFeedGroup"
                            text:streamTools.compact ? "" : qsTr("Add endpoint")
                            hint:qsTr("Add network endpoint")
                            glyph:"live"
                            onClicked:channelEditor.openCreate(true)
                        }
                        ActionButton {
                            objectName:"addChannel"
                            text:qsTr("Add channel"); kind:"primary"; glyph:"plus"
                            onClicked:channelEditor.openCreate(false)
                        }
                    }

                    RowLayout {
                        visible:!!stationManager.filterId
                        Label {
                            text:stationManager.filterName
                            textFormat:Text.PlainText; elide:Text.ElideRight; font.bold:true
                            Layout.fillWidth:true
                        }
                        ActionButton { text:qsTr("Show all channels"); onClicked:stationManager.filterId="" }
                    }
                    GridView {
                        id: streams
                        objectName: "adminChannelTiles"
                        Layout.fillWidth: true; Layout.fillHeight: true
                        clip: true; cacheBuffer: 0
                        cellWidth: Math.floor((width-6)/Math.max(1,Math.floor((width-6)/310)))
                        cellHeight: Math.min(200,Math.round((cellWidth-34)*9/16))+220
                        model: stationManager.filterId ? Admin.channels.filter(c=>c.stationId===stationManager.filterId) : Admin.channels
                        ScrollBar.vertical: ChatScrollBar {}
                        delegate: Item {
                            id: chDelegate
                            required property var modelData
                            required property int index
                            width: streams.cellWidth; height: streams.cellHeight
                            Rectangle {
                                anchors.fill: parent; anchors.margins: 5
                                radius: window.theme.radius
                                color: window.theme.surface
                                border.color: window.theme.border
                                ColumnLayout {
                                    anchors.fill: parent; anchors.margins: 12
                                    spacing: 7
                                    ChannelStill {
                                        Layout.fillWidth: true; Layout.fillHeight: true
                                        order: chDelegate.index; channelId: chDelegate.modelData.id
                                        live: !!chDelegate.modelData.running; video: !!chDelegate.modelData.hasVideo
                                        inView: chDelegate.y+chDelegate.height>streams.contentY && chDelegate.y<streams.contentY+streams.height
                                        onRequested: accept(channelId,Admin.channelPoster(channelId))
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: chDelegate.modelData.name || qsTr("Channel")
                                        textFormat: Text.PlainText; elide: Text.ElideRight
                                        font.pixelSize: 18; font.weight: Font.DemiBold
                                    }
                                    Label {
                                        Layout.fillWidth: true; color: window.theme.textMuted
                                        textFormat:Text.PlainText
                                        text: (chDelegate.modelData.stationName ? chDelegate.modelData.stationName+"  ·  " : "") +
                                              qsTr("%1 viewers   ·   %2 kbps").arg(chDelegate.modelData.viewers || 0)
                                              .arg(chDelegate.modelData.currentBandwidthKbps || chDelegate.modelData.bitrateKbps || Admin.defaultChannelBitrateKbps)
                                        font.pixelSize: 13; elide: Text.ElideRight
                                    }
                                    Label {
                                        Layout.fillWidth: true; color: window.theme.textMuted
                                        text: (chDelegate.modelData.status ? chDelegate.modelData.status+" · " : "") +
                                              qsTr("Video %1 · Audio %2").arg(chDelegate.modelData.videoLabel || "—").arg(chDelegate.modelData.audioLabel || "—")
                                        font.pixelSize: 12; textFormat: Text.PlainText; elide: Text.ElideRight
                                        HoverHandler { id: details }
                                        ToolTip.visible: details.hovered && truncated
                                        ToolTip.text: text
                                    }
                                    RowLayout {
                                        spacing:6
                                        Glyph { name:"edit"; size:14; color:window.theme.accent }
                                        Label {
                                            Layout.fillWidth:true; elide:Text.ElideRight; color:window.theme.accent
                                            text:"@"+(chDelegate.modelData.handle||"")
                                        }
                                        ToolTip.visible:handleHover.hovered
                                        ToolTip.text:qsTr("Edit live channel ID")
                                        HoverHandler { id:handleHover; cursorShape:Qt.PointingHandCursor }
                                        TapHandler { onTapped:{
                                            handleEditor.channel=chDelegate.modelData.id
                                            suffix.text=(chDelegate.modelData.handle||"").slice(5)
                                            handleError.text=""
                                            handleEditor.open()
                                            suffix.selectAll(); suffix.forceActiveFocus()
                                        } }
                                    }
                                    Toggle {
                                        objectName: "allowRecording-"+chDelegate.modelData.id
                                        text: qsTr("Allow recording")
                                        checked: !!chDelegate.modelData.recordingAllowed
                                        onToggled: if (!Admin.allowChannelRecording(chDelegate.modelData.id,checked)) checked=!checked
                                    }
                                    RowLayout {
                                        spacing: 8
                                        ActionButton {
                                            visible: !chDelegate.modelData.stationId || !!chDelegate.modelData.receiving
                                            text: chDelegate.modelData.running || chDelegate.modelData.receiving ? qsTr("Stop") : qsTr("Start")
                                            kind: chDelegate.modelData.running ? "secondary" : "primary"
                                            enabled: Admin.running
                                            onClicked: chDelegate.modelData.running || chDelegate.modelData.receiving ? Admin.stopChannel(chDelegate.modelData.id) : Admin.startChannel(chDelegate.modelData.id)
                                        }
                                        ActionButton {
                                            visible: !chDelegate.modelData.stationId
                                            text: chDelegate.modelData.url ? qsTr("Edit group") : qsTr("Edit")
                                            onClicked: channelEditor.openEdit(chDelegate.modelData)
                                        }
                                        Item { Layout.fillWidth: true }
                                        ActionButton {
                                            glyph: "trash"; hint: qsTr("Remove channel"); kind: "quiet"; ink: window.theme.danger
                                            onClicked: Admin.removeChannel(chDelegate.modelData.id)
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Label {
                        visible: streams.count === 0
                        Layout.alignment: Qt.AlignHCenter
                        text: stationManager.filterId ? qsTr("Add a channel from the paired streaming app.") : Admin.running
                              ? qsTr("No channels yet — press Add channel.")
                              : qsTr("Add channels now. Publishing starts with the server.")
                        color: window.theme.textDim
                        font.pixelSize: 13
                    }
                }

                // 3 — Users
                UserDirectory {
                    onMessageRequested: uid => window.messageUser(uid)
                    onAccountRequested: user => wallet.showUser(user)
                    onPermissionsRequested: user => permissions.edit(user)
                    onPasswordRequested: user => window.resetUser(user)
                    onUsageRequested: window.currentPage=11
                }

                // 4 — Settings
                ScrollView {
                    ScrollBar.vertical: ChatScrollBar {}
                    id: settingsView
                    readonly property bool loadFee: visible && Admin.running
                    onLoadFeeChanged: if (loadFee) Qt.callLater(plans.submit,{op:"STATUS"})
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    ColumnLayout {
                        width: Math.max(1,settingsView.availableWidth - 24)
                        x: 8
                        spacing: 18
                        GridLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 8
                            columns: settingsView.availableWidth>=650 ? 3 : 2
                            uniformCellWidths: true
                            columnSpacing: 10
                            rowSpacing: 10
                            ActionButton {
                                Layout.fillWidth: true; alignLeft: true
                                objectName: "openAllowance"; text: qsTr("Pricing & usage")
                                kind: "selected"; glyph: "coin"
                                hint: qsTr("Set Premium and reset prices and the 30-day limit")
                                enabled: Admin.running; onClicked: allowances.open()
                            }
                            ActionButton {
                                Layout.fillWidth: true; alignLeft: true
                                objectName: "openNetworkUsage"; text: qsTr("Network usage"); glyph: "transfer"
                                hint: qsTr("Choose which messages, files and calls count")
                                onClicked: window.currentPage=11
                            }
                            ActionButton {
                                Layout.fillWidth: true; alignLeft: true
                                objectName: "openStoragePolicy"; text: qsTr("Storage limits"); glyph: "storage"
                                enabled: Admin.running; onClicked: storagePolicy.open()
                            }
                            ActionButton {
                                Layout.fillWidth: true; alignLeft: true
                                enabled:!Admin.starting; objectName: "openPorts"; text: qsTr("Server ports"); glyph: "settings"
                                onClicked: portsDialog.open()
                            }
                            ActionButton {
                                Layout.fillWidth: true; alignLeft: true
                                enabled:!Admin.starting; objectName: "openDatabase"; text: qsTr("Database settings"); glyph: "server"
                                onClicked: databaseDialog.open()
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            ColumnLayout {
                                Layout.fillWidth:true; spacing:4
                                Label { text:qsTr("Credit transfer fee"); font.weight:Font.DemiBold }
                                Label {
                                    Layout.fillWidth:true; wrapMode:Text.Wrap; color:window.theme.textMuted
                                    text:plans.operation==="FEE" && plans.failed ? plans.feedback :
                                         qsTr("Between users only · Current fee %1% · Rounded to 0.01 credit").arg(plans.planState.creditFee ?? 2)
                                }
                            }
                            Field {
                                id:feeField; objectName:"creditFee"; Layout.preferredWidth:70
                                text:String(plans.planState.creditFee ?? 2)
                                validator:IntValidator { bottom:0; top:99 }
                                enabled:Admin.running && !plans.busy
                            }
                            Label {text:"%"}
                            ActionButton {
                                text:qsTr("Save fee")
                                enabled:feeField.enabled && feeField.acceptableInput && Number(feeField.text)!==plans.planState.creditFee
                                onClicked:plans.submit({op:"FEE",percent:Number(feeField.text)})
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true; wrapMode: Text.Wrap
                                text: Admin.running ? qsTr("Streaming changes apply immediately. Stop the service to change its ports or database.")
                                                    : qsTr("Start the service to edit prices, network usage and storage limits.")
                                color: window.theme.textMuted; font.pixelSize: 13
                            }
                            Toggle {
                                objectName: "adminDarkMode"
                                text: qsTr("Dark theme")
                                checked: Shell.darkMode
                                onToggled: Shell.darkMode = checked
                            }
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
                AuditPage { id: auditView; catalog: plans.planState.emoji || [] }
                PlansPage {
                    id: plans
                    onAllowanceRequested:allowances.open()
                    // Load the shared catalog once, even if Pricing was never opened.
                    readonly property bool readingChat: Admin.running && (auditView.visible || direct.visible)
                    onReadingChatChanged: if (readingChat) Qt.callLater(function() {
                        if (readingChat && !busy && !planState.emoji) submit({op:"STATUS"})
                    })
                }
                Item {
                    SpacePanel {
                        id: spaces
                        anchors.fill: parent
                        controller: Admin
                        admin: true
                        onNewsRequested:window.messageUser(Admin.newsAuthor())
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
                AdminChat { id: direct; catalog: plans.planState.emoji || [] }
                StoragePage { id: storagePage; onPolicyRequested:storagePolicy.open() }
                NetworkUsagePage { onPricingRequested:allowances.open() }
                NoticeBoard {
                    admin:true; provider:Admin; busy:plans.busy || !Admin.running
                    notices:plans.planState.notices || []
                    onVisibleChanged: if (visible) plans.submit({op:"STATUS"})
                    Component { id:galleryWindow; ImageGallery {} }
                    onGallery:(items,index)=>galleryWindow.createObject(window,{playlist:items,playlistIndex:index,visible:true})
                    onEdit: entry => noticeEditor.start(entry)
                    Connections {
                        target: Admin
                        function onRunningChanged() {
                            if (Admin.running && window.currentPage===12) Qt.callLater(plans.submit,{op:"STATUS"})
                        }
                    }
                    NoticeEditor { id:noticeEditor }
                }
                Item {}
                }
            }
        }
    }
    AppDialog {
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
                ScrollBar.vertical: ChatScrollBar {}
                Layout.fillWidth: true
                Layout.preferredHeight: 160
                TextArea {
                    id: newsText
                    ContextMenu.menu: EditMenu { editor:newsText }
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
                    onClicked: if (Admin.postNews(newsText.text)) { newsText.clear(); newsDialog.close(); direct.selectPeer(Admin.newsAuthor()); Admin.loadThread(Admin.newsAuthor()) }
                }
            }
        }
    }
    AppDialog {
        id:handleEditor
        modal:true
        parent:Overlay.overlay; anchors.centerIn:parent
        title:qsTr("Live channel ID")
        property string channel
        width:Math.min(parent.width-24,440)
        contentItem:ColumnLayout {
            spacing:12
            RowLayout {
                Label { text:"@live-"; color:window.theme.accent; font.weight:Font.DemiBold }
                Field { id:suffix; Layout.fillWidth:true; maximumLength:40; placeholderText:qsTr("studio_1"); validator:RegularExpressionValidator { regularExpression:/[A-Za-z0-9_]{1,40}/ } }
            }
            Label { text:qsTr("Use letters A–Z, digits and underscores only. The @live- prefix is added automatically. Changing the ID retires the previous link."); wrapMode:Text.Wrap; Layout.fillWidth:true; color:window.theme.textMuted }
            Label { id:handleError; visible:!!text; color:window.theme.danger; wrapMode:Text.Wrap; Layout.fillWidth:true }
            RowLayout {
                Item { Layout.fillWidth:true }
                ActionButton { text:qsTr("Cancel"); onClicked:handleEditor.close() }
                ActionButton {
                    text:qsTr("Save ID"); kind:"primary"; enabled:suffix.acceptableInput
                    onClicked:{
                        handleError.text=Admin.setStreamHandle(handleEditor.channel,suffix.text)
                        if(!handleError.text) handleEditor.close()
                    }
                }
            }
        }
    }
    StreamingServers { id:stationManager }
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
