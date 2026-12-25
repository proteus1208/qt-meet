import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "theme"
import "components"

Popup {
    id: panel
    parent: Overlay.overlay
    objectName: "activityDialog"
    anchors.centerIn: parent
    modal: true
    focus: true
    width: Math.min(parent.width - 36, 880)
    height: Math.min(parent.height - 36, 690)
    padding: 22
    readonly property Theme theme: Theme {}
    property int days: 1
    property var dataSet: ({rows: [], peak: 1, peakExits: 1, active: 0, requests: 0, exits: 0})
    property bool busy: false
    function updateCounts() {
        busy=true
        Admin.requestActivity(days)
    }
    Connections {
        target: Admin
        function onActivityReady(period,result) {
            if (period!==panel.days) return
            panel.dataSet=result
            panel.busy=false
        }
    }

    onOpened: updateCounts()
    onDaysChanged: updateCounts()
    Timer { running: panel.visible; repeat: true; interval: 60000; onTriggered: panel.updateCounts() }
    background: PanelSurface { color: panel.theme.surface; radius: panel.theme.radius; border.color: panel.theme.border }
    contentItem: ColumnLayout {
        spacing: 14
        RowLayout {
            Label { Layout.fillWidth: true; text: qsTr("Statistics"); font.pixelSize: 22; font.weight: Font.DemiBold }
            Repeater {
                model: [1,7,30,365,0]
                delegate: ActionButton {
                    required property int modelData
                    text: modelData===1 ? qsTr("1 day") : modelData===7 ? qsTr("Week") : modelData===30 ? qsTr("Month") : modelData===365 ? qsTr("Year") : qsTr("All time")
                    kind: panel.days===modelData ? "selected" : "quiet"
                    onClicked: panel.days=modelData
                }
            }
            ActionButton { glyph: "close"; hint: qsTr("Close"); kind: "quiet"; onClicked: panel.close() }
        }
        Label {
            Layout.fillWidth:true; wrapMode:Text.Wrap
            text: panel.busy || !panel.dataSet.calculated ? qsTr("Calculating usage…") :
                  (panel.days===1 ? qsTr("Today by hour") : panel.days===365 || panel.days===0 ? qsTr("Monthly totals") : qsTr("Daily totals")) +
                  qsTr(" · Server time %1 · Cached for 1 hour").arg(Qt.formatDateTime(panel.dataSet.calculated,"MMM d hh:mm"))
            color: panel.theme.textMuted
        }
        BusyIndicator {
            Layout.alignment: Qt.AlignCenter
            running: panel.busy; visible: running
        }
        component Bars: ColumnLayout {
            id: series
            visible: !panel.busy
            required property string label
            required property string field
            required property real peak
            required property color ink
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8
            RowLayout {
                spacing: 8
                Rectangle { implicitWidth: 10; implicitHeight: 10; radius: 5; color: series.ink }
                Label { text: series.label; font.pixelSize: 15; font.weight: Font.DemiBold }
                Label { text: Number(panel.dataSet[series.field]).toLocaleString(Qt.locale(),"f",0); color: series.ink; font.pixelSize: 18; font.bold: true }
                Item { Layout.fillWidth: true }
                Label { visible: series.field!=="active"; text: qsTr("Peak  %1").arg(series.peak); color: panel.theme.textMuted }
            }
            Rectangle {
                color: panel.theme.surfaceHover
                radius: panel.theme.radiusSm
                Layout.fillWidth: true
                Layout.fillHeight: true
                readonly property real scaleMax: Math.max(1, series.peak)
                Repeater {
                    model: 3
                    delegate: Item {
                        required property int index
                        readonly property real value: index===0 ? 0 : index===1 ? Math.floor(parent.scaleMax/2) : parent.scaleMax
                        visible: index!==1 || (value>0 && plot.height>=86)
                        x: 8; width: parent.width-18
                        y: plot.y+plot.height-22-(plot.height-26)*value/parent.scaleMax
                        Label {
                            width: 52; anchors.verticalCenter: parent.verticalCenter
                            horizontalAlignment: Text.AlignRight; font.pixelSize: 11
                            color: panel.theme.textMuted
                            text: value>=1000000 ? Number(value/1000000).toFixed(1)+"M" :
                                  value>=10000 ? Number(value/1000).toFixed(1)+"k" : value
                        }
                        Rectangle { x: 60; width: parent.width-60; height: 1; color: panel.theme.textDim; opacity: 0.26 }
                    }
                }
                Row {
                    id: plot
                    anchors.fill: parent
                    anchors.margins: 10
                    anchors.leftMargin: 68
                    anchors.rightMargin: 24
                    Repeater {
                        model: panel.dataSet.rows
                        delegate: Item {
                            id: bucket
                            required property var modelData
                            required property int index
                            readonly property real count: modelData[series.field]
                            width: plot.width/panel.dataSet.rows.length
                            height: plot.height
                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 22
                                width: Math.min(48, parent.width*0.7)
                                height: bucket.count ? Math.max(3,(parent.height-26)*bucket.count/Math.max(1,series.peak)) : 1
                                radius: 3
                                color: bucket.count ? series.ink : panel.theme.textDim
                                opacity: hover.hovered ? 1 : 0.8
                            }
                            Label {
                                anchors.bottom: parent.bottom
                                anchors.horizontalCenter: parent.horizontalCenter
                                visible: bucket.index % Math.max(1,Math.ceil(60/Math.max(1,bucket.width)))===0
                                text: bucket.modelData.label
                                font.pixelSize: 11
                                color: panel.theme.textMuted
                            }
                            HoverHandler { id: hover }
                            ToolTip.visible: hover.hovered
                            ToolTip.text: modelData.label + "  ·  " + bucket.count
                        }
                    }
                }
            }
        }
        Bars { label: qsTr("Peak active users"); field:"active"; peak:panel.dataSet.active; ink: "#53c5a4" }
        Bars { label: qsTr("Requests"); field: "requests"; peak: panel.dataSet.peak; ink: panel.theme.accent }
        Bars { label: qsTr("Unexpected exits"); field: "exits"; peak: panel.dataSet.peakExits; ink: panel.theme.danger }
        Label {
            text: qsTr("Active users have a foreground chat window. Requests include messages, files and API calls.")
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.pixelSize: 12
            color: panel.theme.textMuted
        }
    }
}
