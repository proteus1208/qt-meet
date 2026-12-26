import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "components"
import "theme"

Item {
    id: page
    property string station: "*"
    readonly property var servers: {
        const choices=[{id:"*", name:qsTr("All channels")}, {id:"", name:qsTr("Main server")}]
        for (const server of Call.streamingServers) choices.push(server)
        return choices
    }
    onServersChanged: if (!servers.some(s => s.id===station)) station="*"
    readonly property Theme theme: Theme {}
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 23
        spacing: 16
        RowLayout {
            Layout.fillWidth: true
            Label { text: qsTr("Live channels"); font.pixelSize: 24; font.bold: true; Layout.fillWidth: true }
            ActionButton { text: qsTr("Refresh"); glyph: "refresh"; onClicked: Call.refreshChannels() }
        }
        RowLayout {
            visible: Call.streamingServers.length>0
            Layout.fillWidth:true
            Label { visible:page.width>=475; text:qsTr("Streaming servers"); color:page.theme.textMuted }
            ChoiceBox {
                id: filter
                objectName:"streamingServerFilter"
                Layout.fillWidth:true; Layout.maximumWidth:350; Layout.minimumWidth:90
                model:page.servers.map(s => s.name + (s.id && s.id!=="*" ? (s.online ? qsTr("  ·  Online") : qsTr("  ·  Offline")) : ""))
                currentIndex:Math.max(0,page.servers.findIndex(s => s.id===page.station))
                onActivated:i => page.station=page.servers[i].id
            }
            Item { Layout.fillWidth:true }
            Label { text:qsTr("%1 live").arg(streams.model.filter(c => c.running).length); color:page.theme.accent }
        }
        GridView {
            id: streams
            objectName: "channelTiles"
            Layout.fillWidth: true; Layout.fillHeight: true
            clip: true; cacheBuffer: 0
            cellWidth: Math.floor((width-6)/Math.max(1,Math.floor((width-6)/278)))
            cellHeight: Math.min(220,Math.round((cellWidth-32)*9/16))+108
            model: page.station==="*" ? Call.channels : Call.channels.filter(c => c.stationId===page.station)
            ScrollBar.vertical: ChatScrollBar {}
            Label {
                visible: !streams.count; anchors.centerIn: parent
                color: page.theme.textMuted; text: qsTr("No channels available")
            }
            delegate: Item {
                id: tile
                required property var modelData
                required property int index
                width: streams.cellWidth; height: streams.cellHeight
                function watch() { if (!Call.joining && modelData.running) Call.joinChannel(modelData.id) }
                Rectangle {
                    anchors.fill: parent; anchors.margins: 6
                    color: hot.hovered ? page.theme.surfaceHover : page.theme.surface
                    radius: 15; border.color: hot.hovered ? page.theme.accent : page.theme.border
                    HoverHandler { id: hot; enabled: tile.modelData.running; cursorShape: Qt.PointingHandCursor }
                    ColumnLayout {
                        anchors.fill: parent; anchors.margins: 10
                        spacing: 9
                        ChannelStill {
                            id: still
                            TapHandler { onTapped: tile.watch() }
                            objectName: "poster-"+channelId
                            Layout.fillWidth: true; Layout.fillHeight: true
                            order: tile.index; channelId: tile.modelData.id
                            live: tile.modelData.running; video: tile.modelData.hasVideo
                            inView: tile.y+tile.height>streams.contentY && tile.y<streams.contentY+streams.height
                            onRequested: Call.requestChannelPreview(channelId)
                            Connections {
                                target: Call
                                function onChannelPreviewReady(id,url) { still.accept(id,url) }
                            }
                        }
                        RowLayout {
                            Layout.leftMargin: 3; Layout.rightMargin: 3
                            ColumnLayout {
                                spacing: 3
                                Label {
                                    text: tile.modelData.name; font.pixelSize: 16; font.weight: Font.DemiBold
                                    Layout.fillWidth: true; textFormat: Text.PlainText; elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true; elide: Text.ElideRight
                                    textFormat:Text.PlainText
                                    text: (tile.modelData.stationName ? tile.modelData.stationName+"  ·  " : "") + qsTr("%1 viewers").arg(tile.modelData.viewers)+"   ·   "+(tile.modelData.hasVideo ? qsTr("%1 kbps").arg(tile.modelData.bitrateKbps) : qsTr("Audio only"))
                                    color: page.theme.textMuted; font.pixelSize: 12
                                }
                                Label {
                                    Layout.fillWidth:true; elide:Text.ElideRight
                                    text:"@"+(tile.modelData.handle || "")
                                    font.pixelSize:12; color:page.theme.accent
                                    ToolTip.visible:hotLink.hovered
                                    ToolTip.text:qsTr("Copy channel link")+"  ·  "+(tile.modelData.recordingAllowed?qsTr("Recording allowed"):qsTr("Viewing only"))
                                    HoverHandler { id:hotLink; cursorShape:Qt.PointingHandCursor }
                                    MouseArea { anchors.fill:parent; onClicked:Chat.copyText(parent.text) }
                                }
                            }
                            ActionButton {
                                kind: "primary"; glyph: "play"; cornerRadius: 21
                                enabled: !Call.joining && tile.modelData.running
                                hint: qsTr("Watch %1").arg(tile.modelData.name)
                                onClicked: tile.watch()
                            }
                        }
                    }
                }
            }
        }
    }
}
