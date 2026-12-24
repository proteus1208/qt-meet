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
    height: Math.min(parent.height - 36, 544)
    padding: 22
    readonly property Theme theme: Theme {}
    property int days: 1
    property var dataSet: ({rows: [], peak: 1, peakExits: 1, requests: 0, exits: 0})
    function updateCounts() { dataSet = Admin.activity(days) }
    onOpened: updateCounts()
    onDaysChanged: updateCounts()
    Timer { running: panel.visible; repeat: true; interval: 5000; onTriggered: panel.updateCounts() }
    background: PanelSurface { color: panel.theme.surface; radius: panel.theme.radius; border.color: panel.theme.border }
    contentItem: ColumnLayout {
        spacing: 14
        RowLayout {
            Label { Layout.fillWidth: true; text: qsTr("Server activity"); font.pixelSize: 22; font.weight: Font.DemiBold }
            Repeater {
                model: [1,7,30]
                delegate: ActionButton {
                    required property int modelData
                    text: modelData===1 ? qsTr("1 day") : modelData===7 ? qsTr("1 week") : qsTr("1 month")
                    kind: panel.days===modelData ? "selected" : "quiet"
                    onClicked: panel.days=modelData
                }
            }
            ActionButton { glyph: "close"; hint: qsTr("Close"); kind: "quiet"; onClicked: panel.close() }
        }
        Label {
            text: panel.days===1 ? qsTr("Today by hour · Server local time") : qsTr("Daily totals through today · Server local time")
            color: panel.theme.textMuted
        }
        component Bars: ColumnLayout {
            id: series
            required property string label
            required property string field
            required property real peak
            required property color ink
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8
            RowLayout {
                Rectangle { implicitWidth: 10; implicitHeight: 10; radius: 5; color: series.ink }
                Label { text: series.label; font.pixelSize: 15; font.weight: Font.DemiBold }
                Label { text: Number(panel.dataSet[series.field]).toLocaleString(Qt.locale(),"f",0); color: series.ink; font.pixelSize: 18; font.bold: true }
                Item { Layout.fillWidth: true }
                Label { text: qsTr("Peak  %1").arg(series.peak); color: panel.theme.textMuted }
            }
            Rectangle {
                color: panel.theme.surfaceHover
                radius: panel.theme.radiusSm
                Layout.fillWidth: true
                Layout.fillHeight: true
                Row {
                    id: plot
                    anchors.fill: parent
                    anchors.margins: 10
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
                                visible: panel.days===7 || (panel.days===1 ? bucket.index%3===0 : bucket.index%5===0)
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
        Bars { label: qsTr("Requests"); field: "requests"; peak: panel.dataSet.peak; ink: panel.theme.accent }
        Bars { label: qsTr("Unexpected exits"); field: "exits"; peak: panel.dataSet.peakExits; ink: panel.theme.danger }
        Label {
            text: qsTr("Counts app requests, file requests and API calls. Production recovery retries up to three times.")
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.pixelSize: 12
            color: panel.theme.textMuted
        }
    }
}
