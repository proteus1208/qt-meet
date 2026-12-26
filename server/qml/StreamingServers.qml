import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "components"

AppDialog {
    id: dialog
    property string filterId
    property string filterName
    parent:Overlay.overlay
    anchors.centerIn:parent
    width:Math.min(parent.width-24,610)
    height:Math.min(parent.height-24,540)
    title:qsTr("Streaming servers")
    closeOnly:true
    onClosed:{ code.clear(); serverName.clear() }
    contentItem:ColumnLayout {
        spacing:12
        Label {
            Layout.fillWidth:true; wrapMode:Text.Wrap; color:dialog.dialogTheme.textMuted
            text:Admin.running ? qsTr("Name a computer, then enter its pairing code in QtMeet Streaming Server. Viewers connect through this server.") : qsTr("Start the main server to pair a computer.")
        }
        RowLayout {
            visible:!code.text
            Field { id:serverName; objectName:"stationName"; Layout.fillWidth:true; maximumLength:64; placeholderText:qsTr("Server name, e.g. Studio A") }
            ActionButton {
                objectName:"pairStation"; kind:"primary"; text:qsTr("Create code")
                enabled:Admin.running && !!serverName.text.trim()
                onClicked:{
                    code.text=Admin.pairStreamingServer(serverName.text)
                    if(code.text) { code.cursorPosition=0; serverName.clear() }
                }
            }
        }
        Label {
            visible:!!code.text; Layout.fillWidth:true; wrapMode:Text.Wrap
            text:qsTr("Copy this private code now. You will only see it once.")
            color:dialog.dialogTheme.accent
        }
        RowLayout {
            visible:!!code.text
            Field { id:code; objectName:"stationCode"; Layout.fillWidth:true; readOnly:true }
            ActionButton { kind:"primary"; text:qsTr("Copy"); onClicked:{code.selectAll();code.copy()} }
            ActionButton { text:qsTr("Done"); onClicked:code.clear() }
        }
        ListView {
            id:nodes
            Layout.fillWidth:true; Layout.fillHeight:true
            clip:true; spacing:6; model:Admin.streamingServers
            ScrollBar.vertical:ChatScrollBar {}
            Label { anchors.centerIn:parent; visible:!nodes.count; text:qsTr("No computers paired"); color:dialog.dialogTheme.textMuted }
            delegate:Rectangle {
                required property var modelData
                width:nodes.width-10; height:68; radius:10
                color:dialog.dialogTheme.surface
                border.color:dialog.dialogTheme.border
                RowLayout {
                    anchors.fill:parent; anchors.margins:10; spacing:10
                    Rectangle { width:9; height:9; radius:5; color:modelData.online ? "#35cc98" : dialog.dialogTheme.textDim }
                    ColumnLayout {
                        Layout.fillWidth:true; spacing:3
                        Label { text:modelData.name; textFormat:Text.PlainText; font.bold:true; Layout.fillWidth:true; elide:Text.ElideRight }
                        Label {
                            color:dialog.dialogTheme.textMuted; font.pixelSize:12
                            text:(modelData.online ? qsTr("Online") : qsTr("Offline"))+"  ·  "+qsTr("%1 of %2 live").arg(modelData.live).arg(modelData.channels)
                        }
                    }
                    ActionButton {
                        text:qsTr("Channels")
                        onClicked:{ dialog.filterId=modelData.id; dialog.filterName=modelData.name; dialog.close() }
                    }
                    ActionButton {
                        text:qsTr("Revoke"); kind:"quiet"; ink:dialog.dialogTheme.danger
                        onClicked:{ confirm.station=modelData; confirm.open() }
                    }
                }
            }
        }
    }
    AppDialog {
        id:confirm
        property var station
        parent:Overlay.overlay; anchors.centerIn:parent; width:Math.min(parent.width-24,420)
        title:qsTr("Revoke streaming server?")
        destructive:true; confirmLabel:qsTr("Revoke")
        contentItem:Column {
            Label {
                width:confirm.availableWidth
                text:qsTr("This disconnects %1, removes all its channels and invalidates its pairing code.").arg(confirm.station ? confirm.station.name : "")
                textFormat:Text.PlainText; wrapMode:Text.Wrap
            }
        }
        onAccepted:if(Admin.revokeStreamingServer(station.id) && dialog.filterId===station.id) dialog.filterId=""
    }
}
