import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtMeet
import "components"
import "theme"

ApplicationWindow {
    id: window
    readonly property bool nativeCaption: Qt.platform.os === "windows"
    flags: Qt.Window | Qt.WindowSystemMenuHint | Qt.WindowMinMaxButtonsHint | Qt.WindowCloseButtonHint
           | (nativeCaption ? Qt.FramelessWindowHint : 0)
    width: 950; height: 690
    minimumWidth: 620; minimumHeight: 600
    visible: true
    title: qsTr("QtMeet Streaming Server")
    Component.onCompleted:Station.restoreSession()
    AppDialog {
        id:settings
        parent:Overlay.overlay; anchors.centerIn:parent
        width:Math.min(parent.width-40,450)
        title:qsTr("Startup settings"); closeOnly:true
        contentItem:ColumnLayout {
            spacing:12
            Toggle {
                objectName:"stationStartup"
                text:qsTr("Start with Windows")
                enabled:Shell.installedClient; checked:Shell.startAtLogin
                onClicked:Shell.startAtLogin=checked
            }
            Label {
                visible:!Shell.installedClient; text:qsTr("Available after installing Streaming Server.")
                color:window.theme.textMuted; Layout.fillWidth:true; wrapMode:Text.Wrap
            }
            Toggle {
                objectName:"stationResume"
                text:qsTr("Resume live channels on launch")
                enabled:Station.online && Station.remembered
                checked:Station.resumeOnLaunch
                onClicked:Station.resumeOnLaunch=checked
            }
            Label {
                Layout.fillWidth:true; wrapMode:Text.Wrap; color:window.theme.textMuted
                text:Station.online && Station.remembered ?
                    qsTr("Reconnect and publish the channels left running when you quit, including full desktops and computer audio. Choose windows, areas and individual displays again. Disconnect turns this off.") :
                    qsTr("Connect with a saved pairing code to enable automatic publishing.")
            }
        }
    }
    readonly property Theme theme: Theme {}
    color: theme.bg
    palette.windowText: theme.text
    palette.text: theme.text
    palette.buttonText: theme.text
    font.family: Qt.platform.os === "windows" ? "Segoe UI" : Qt.application.font.family
    font.pixelSize: 14

    header: Column {
        DesktopHeader {
            width: parent.width
            host: window
            admin: true
            adminTitle: qsTr("Streaming Server")
            visible: window.nativeCaption
        }
        Rectangle {
            width: parent.width
            height: 62
            color: window.theme.surface
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 22; anchors.rightMargin: 22
                spacing: 12
                Label {
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: Station.online ? Station.name+"  ·  "+Station.host+":"+Station.port : qsTr("Device publishing")
                    textFormat: Text.PlainText; elide: Text.ElideRight
                    font.pixelSize: 16; font.weight: Font.DemiBold
                }
                Rectangle {
                    implicitHeight:30; implicitWidth:badge.implicitWidth+24; radius:15
                    color: Station.online ? window.theme.successSoft : window.theme.surfaceAlt
                    Label {
                        id:badge
                        anchors.centerIn:parent
                        text:Station.online ? qsTr("●  Connected") : Station.connecting ? qsTr("Connecting") : qsTr("Offline")
                        color:Station.online ? window.theme.success : window.theme.textMuted
                        font.weight:Font.DemiBold; font.pixelSize:12
                    }
                }
                ActionButton { glyph:"settings"; hint:qsTr("Startup settings"); onClicked:settings.open() }
                ActionButton { visible:Station.online; text:qsTr("Disconnect"); onClicked:Station.disconnectStation() }
            }
            Rectangle { anchors.bottom:parent.bottom; width:parent.width; height:1; color:window.theme.border }
        }
    }

    PanelSurface {
        visible:!Station.online; anchors.centerIn:parent
        width:Math.min(parent.width-44,500); height:form.implicitHeight+48
        ColumnLayout {
            id:form
            anchors.fill:parent; anchors.margins:24
            spacing:12
            Label { text:qsTr("Connect to the main server"); font.bold:true; font.pixelSize:22 }
            Label {
                Layout.fillWidth:true; wrapMode:Text.Wrap; color:window.theme.textMuted
                text:qsTr("Get a pairing code in the main server app under Live streams → Streaming servers.")
            }
            RowLayout {
                spacing:10; Layout.topMargin:6
                ColumnLayout {
                    Layout.fillWidth:true
                    Label { text:qsTr("Host or IP address") }
                    Field {
                        id:hostField
                        Layout.fillWidth:true; enabled:!Station.connecting
                        text:Station.host; placeholderText:"192.168.1.10"; glyph:"server"
                    }
                }
                ColumnLayout {
                    Label { text:qsTr("TCP port") }
                    Field {
                        id:portField
                        Layout.preferredWidth:100; enabled:!Station.connecting
                        text:Station.port; validator:IntValidator {bottom:1; top:65535}
                    }
                }
            }
            Label { text:qsTr("Pairing code") }
            Field {
                id:codeField
                Layout.fillWidth:true; enabled:!Station.connecting
                glyph:"lock"; echoMode:TextInput.Password
                placeholderText:Station.remembered ? qsTr("Saved on this computer") : qsTr("Paste code here")
                onAccepted:link.click()
            }
            RowLayout {
                Toggle {
                    id:remember
                    Layout.fillWidth:true; visible:Station.canRemember; enabled:!Station.connecting
                    text:qsTr("Remember on this computer")
                    checked:Station.remembered
                }
                ActionButton {
                    visible:Station.remembered; enabled:!Station.connecting
                    text:qsTr("Forget"); kind:"quiet"; onClicked:{ Station.forget(); remember.checked=false }
                }
            }
            Label {
                visible:!!text; Layout.fillWidth:true; wrapMode:Text.Wrap; textFormat:Text.PlainText
                text:Station.status; color:Station.connecting ? window.theme.textMuted : window.theme.danger
            }
            ActionButton {
                id:link
                Layout.fillWidth:true; kind:Station.connecting ? "secondary" : "primary"
                text:Station.connecting ? qsTr("Cancel") : qsTr("Connect")
                enabled:Station.connecting || (!!hostField.text.trim() && portField.acceptableInput && (!!codeField.text || Station.remembered))
                onClicked:{
                    if(Station.connecting) Station.disconnectStation()
                    else Station.connectStation(hostField.text,Number(portField.text),codeField.text,remember.checked)
                }
            }
        }
    }

    Connections {
        target:Station
        function onConnectionChanged() {
            if(Station.online) codeField.clear()
            else { screenPicker.close(); editor.close(); deletion.close() }
        }
    }

    ColumnLayout {
        visible:Station.online
        anchors.fill:parent; anchors.margins:22; spacing:14
        RowLayout {
            Layout.fillWidth:true
            ColumnLayout {
                spacing:4
                Label { text:qsTr("Device channels"); font.pixelSize:23; font.bold:true }
                Label {
                    text:qsTr("%1 live  ·  %2 configured").arg(Station.channels.filter(c=>c.live).length).arg(Station.channels.length)
                    color:window.theme.textMuted
                }
            }
            Item { Layout.fillWidth:true }
            ActionButton { glyph:"refresh"; text:window.width>730 ? qsTr("Refresh devices") : ""; hint:qsTr("Refresh devices"); onClicked:Station.refreshDevices() }
            ActionButton { objectName:"addDevice"; glyph:"plus"; text:qsTr("Add channel"); kind:"primary"; onClicked:editor.setup(null) }
        }
        Label { visible:!!text; text:Station.status; Layout.fillWidth:true; wrapMode:Text.Wrap; color:window.theme.danger; textFormat:Text.PlainText }
        GridView {
            id:grid
            Layout.fillHeight:true; Layout.fillWidth:true
            clip:true; model:Station.channels
            cellWidth:Math.floor((width-8)/Math.max(1,Math.floor((width-8)/360)))
            cellHeight:395
            ScrollBar.vertical:ChatScrollBar {}
            ColumnLayout {
                visible:!grid.count; anchors.centerIn:parent; spacing:12
                Rectangle {
                    Layout.alignment:Qt.AlignHCenter; width:78; height:78; radius:24
                    color:window.theme.accentSoft
                    Glyph { anchors.centerIn:parent; name:"live"; color:window.theme.accent; size:42 }
                }
                Label { Layout.alignment:Qt.AlignHCenter; font.pixelSize:20; font.bold:true; text:qsTr("Publish your first channel") }
                Label {
                    Layout.alignment:Qt.AlignHCenter; horizontalAlignment:Text.AlignHCenter
                    Layout.preferredWidth:370; wrapMode:Text.Wrap; color:window.theme.textMuted
                    text:qsTr("Choose a camera, screen, microphone or computer audio. The main server distributes the stream to viewers.")
                }
                ActionButton { Layout.alignment:Qt.AlignHCenter; text:qsTr("Choose inputs"); glyph:"video"; onClicked:editor.setup(null) }
            }
            delegate:Item {
                id:tile
                required property var modelData
                width:grid.cellWidth; height:grid.cellHeight
                Rectangle {
                    anchors.fill:parent; anchors.margins:5
                    radius:16; color:window.theme.surface; border.color:window.theme.border
                    ColumnLayout {
                        anchors.fill:parent; anchors.margins:14; spacing:8
                        Rectangle {
                            Layout.fillWidth:true; Layout.preferredHeight:145
                            radius:10; color:"#080d18"
                            Image { anchors.fill:parent; source:tile.modelData.live ? tile.modelData.poster : ""; fillMode:Image.PreserveAspectFit }
                            Glyph {
                                anchors.centerIn:parent; size:40; color:"#77859c"
                                visible:!tile.modelData.live || !tile.modelData.poster
                                name:tile.modelData.camera ? "video" : "mic"
                            }
                            Rectangle {
                                x:10; y:10; width:stateLabel.implicitWidth+20; height:27; radius:8
                                color:tile.modelData.live ? "#073d31" : "#253043"
                                Label {
                                    id:stateLabel; anchors.centerIn:parent
                                    text:tile.modelData.status; font.weight:Font.DemiBold; font.pixelSize:12
                                    color:tile.modelData.live ? "#64efbe" : "#e0e7f5"
                                }
                            }
                        }
                        RowLayout {
                            Label { Layout.fillWidth:true; text:tile.modelData.title; textFormat:Text.PlainText; elide:Text.ElideRight; font.pixelSize:18; font.bold:true }
                            Glyph { name:"eye"; color:window.theme.textMuted; size:16 }
                            Label { text:tile.modelData.viewers; color:window.theme.textMuted }
                        }
                        Label {
                            Layout.fillWidth:true; elide:Text.ElideRight; color:window.theme.accent; font.pixelSize:12
                            text:tile.modelData.handle ? "@"+tile.modelData.handle : ""
                        }
                        Repeater {
                            model:[tile.modelData.camera,tile.modelData.mic]
                            RowLayout {
                                required property int index
                                required property string modelData
                                Glyph { name:index===0?"video":"mic"; size:17; color:window.theme.textMuted }
                                Label {
                                    Layout.fillWidth:true; color:window.theme.textMuted; textFormat:Text.PlainText
                                    text:modelData || (index===0 ? qsTr("No video") : qsTr("No audio")); elide:Text.ElideRight
                                }
                            }
                        }
                        Label {
                            Layout.fillWidth:true; textFormat:Text.PlainText; font.pixelSize:12; elide:Text.ElideRight
                            color:tile.modelData.error ? window.theme.danger : window.theme.textDim
                            text:tile.modelData.error || (tile.modelData.kbps ? qsTr("Video target  ·  %1 kbps").arg(tile.modelData.kbps) : "")
                            HoverHandler { id:hover }
                            ToolTip.visible:hover.hovered && truncated; ToolTip.text:text
                        }
                        Item { Layout.fillHeight:true }
                        RowLayout {
                            enabled:!tile.modelData.busy
                            ActionButton {
                                glyph:tile.modelData.wanted ? "stop" : "play"
                                text:tile.modelData.wanted ? qsTr("Stop") : qsTr("Start")
                                kind:tile.modelData.wanted ? "danger" : "primary"
                                onClicked:tile.modelData.wanted ? Station.stop(tile.modelData.id) : Station.start(tile.modelData.id)
                            }
                            Item { Layout.fillWidth:true }
                            ActionButton { enabled:!tile.modelData.wanted; text:qsTr("Edit"); onClicked:editor.setup(tile.modelData) }
                            ActionButton {
                                enabled:!tile.modelData.wanted; glyph:"trash"; hint:qsTr("Remove channel"); kind:"quiet"; ink:window.theme.danger
                                onClicked:{ deletion.channelId=tile.modelData.id; deletion.open() }
                            }
                        }
                    }
                }
            }
        }
    }

    ScreenSharePicker {
        id:screenPicker
        sessionCall:Station
        publishing:true
        onPublishRequested:(kind,source,priority,audio)=>{
            validation.text=Station.publishScreen(editor.channelId,channelName.text,kind,source,priority,audio)
            if (!validation.text) editor.close()
        }
    }
    AppDialog {
        id:editor
        property bool screen:false
        property string channelId
        parent:Overlay.overlay; anchors.centerIn:parent
        width:Math.min(parent.width-40,480)
        title:channelId ? qsTr("Edit channel") : qsTr("Add channel")
        function setup(row) {
            channelId=row ? row.id : ""
            channelName.text=row ? row.title : ""
            screen=!!row?.screen
            videoSource.currentIndex=row ? row.videoIndex : 0
            audioSource.currentIndex=row ? row.audioIndex : 0
            validation.text=""
            open()
            channelName.forceActiveFocus()
        }
        contentItem:ColumnLayout {
            spacing:10
            Label { text:qsTr("Channel name") }
            Field { id:channelName; Layout.fillWidth:true; placeholderText:qsTr("e.g. Conference room"); maximumLength:80 }
            RowLayout {
                ActionButton { Layout.fillWidth:true; glyph:"video"; kind:!editor.screen?"selected":"secondary"; text:qsTr("Devices"); onClicked:editor.screen=false }
                ActionButton { Layout.fillWidth:true; glyph:"screen"; kind:editor.screen?"selected":"secondary"; text:qsTr("Share screen"); onClicked:editor.screen=true }
            }
            Label { visible:!editor.screen; text:qsTr("Camera") }
            ChoiceBox { visible:!editor.screen; id:videoSource; Layout.fillWidth:true; model:Station.cameras }
            Label { visible:!editor.screen; text:qsTr("Audio source · Microphone or system output") }
            ChoiceBox { visible:!editor.screen; id:audioSource; Layout.fillWidth:true; model:Station.microphones }
            Label {
                Layout.fillWidth:true; wrapMode:Text.Wrap; color:window.theme.textMuted
                text:editor.screen ? qsTr("Choose a window, an area, a display or the entire desktop. You can include computer audio and adjust the sharing priority.") :
                    videoSource.count===1 && audioSource.count===1 ? qsTr("No input devices found. Connect a device and refresh.") :
                    qsTr("Choose at least one input. Publishing makes the channel available to people on the main server.")
            }
            Label { id:validation; visible:!!text; color:window.theme.danger; Layout.fillWidth:true; wrapMode:Text.Wrap }
            RowLayout {
                Layout.topMargin:6
                ActionButton {
                    glyph:"refresh"; hint:qsTr("Refresh devices")
                    onClicked:{ Station.refreshDevices(); videoSource.currentIndex=0; audioSource.currentIndex=0 }
                }
                Item { Layout.fillWidth:true }
                ActionButton { text:qsTr("Cancel"); onClicked:editor.close() }
                ActionButton {
                    text:editor.screen?qsTr("Choose screen…"):qsTr("Publish"); glyph:"live"; kind:"primary"
                    enabled:!!channelName.text.trim() && (editor.screen || audioSource.currentIndex>0 || videoSource.currentIndex>0)
                    onClicked:{
                        if (editor.screen) { screenPicker.open(); return }
                        validation.text=Station.publish(editor.channelId,channelName.text,videoSource.currentIndex,audioSource.currentIndex)
                        if(!validation.text) editor.close()
                    }
                }
            }
        }
    }
    AppDialog {
        id:deletion
        property string channelId
        parent:Overlay.overlay; anchors.centerIn:parent
        width:Math.min(parent.width-40,420)
        title:qsTr("Remove channel?")
        confirmLabel:qsTr("Remove"); destructive:true
        contentItem:Column {
            Label { width:deletion.availableWidth; wrapMode:Text.Wrap; text:qsTr("This removes the channel from this computer, the main server and all client lists.") }
        }
        onAccepted:Station.remove(channelId)
    }
}
