import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "../theme"

Popup {
    id: panel
    required property var sessionCall
    objectName: "qualityPanel"
    property bool watching: false
    readonly property Theme theme: Theme {}
    readonly property var stats: panel.sessionCall.quality
    readonly property bool busy: stats.valid && (stats.loss >= 3 || stats.jitter >= 35 || stats.delay >= 60)
    readonly property bool limited: !watching && panel.sessionCall.automaticQuality && stats.target < panel.sessionCall.bandwidthKbps
    readonly property color tone: !stats.valid ? theme.textMuted : busy ? theme.danger
                                  : limited || stats.deviceLimited ? "#ffc783" : theme.success
    readonly property string stateLabel: !stats.valid ? qsTr("Waiting for media")
        : busy ? qsTr("Congested") : stats.receiverLimited ? qsTr("Viewer limit")
        : stats.deviceLimited ? qsTr("Device limit") : limited ? qsTr("Recovering") : qsTr("Stable")

    function backend(name, us) {
        if (!name) return qsTr("Idle")
        const label = ({ h264_mf_hw: "MF GPU", h264_mf: "MF", h264_nvenc: "NVENC",
                         h264_amf: "AMF", h264_qsv: "Quick Sync", h264_vaapi: "VAAPI",
                         libx264: "x264", libopenh264: "OpenH264" })[name] || name
        return us > 0 ? label + " · " + (us / 1000).toFixed(1) + " ms" : label
    }

    width: 392
    padding: 20
    background: PanelSurface { color: panel.theme.surface; radius: panel.theme.radius; border.color: panel.theme.border }
    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: qsTr("Connection quality")
                font.pixelSize: 18
                font.weight: Font.DemiBold
            }
            ActionButton {
                implicitHeight: 30
                kind: "quiet"; glyph: "close"; hint: qsTr("Close")
                onClicked: panel.close()
            }
        }
        RowLayout {
            spacing: panel.theme.gapSm
            Rectangle { implicitWidth: 8; implicitHeight: 8; radius: 4; color: panel.tone }
            Label { text: panel.stateLabel; color: panel.tone; font.weight: Font.DemiBold }
            Item { Layout.fillWidth: true }
            Label {
                visible: panel.stats.valid
                color: panel.theme.textMuted
                text: panel.stats.multicast ? qsTr("Multicast video") : qsTr("WebRTC")
                font.pixelSize: 12
            }
        }
        RowLayout {
            spacing: panel.theme.gapSm
            Metric { label: qsTr("Packet loss"); reading: Number(panel.stats.loss).toFixed(1) + "%" }
            Metric { label: qsTr("Jitter"); reading: panel.stats.jitter + " ms" }
            Metric { label: qsTr("Received"); reading: panel.stats.delivered > 0 ? panel.stats.delivered + " kbps" : "—" }
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            rowSpacing: 5
            columnSpacing: 10
            Label { text: qsTr("Rendering"); color: panel.theme.textMuted }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                text: panel.stats.renderer + (panel.stats.cpu >= 0 ? qsTr("  ·  CPU %1%").arg(panel.stats.cpu) : "")
            }
            Label { text: qsTr("H.264 send"); visible: !panel.watching; color: panel.theme.textMuted }
            Label {
                visible: !panel.watching
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                text: panel.backend(panel.stats.encoder, panel.stats.encodeUs)
            }
            Label { text: qsTr("H.264 receive"); color: panel.theme.textMuted }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideMiddle
                text: panel.backend(panel.stats.decoder, panel.stats.decodeUs)
            }
        }
        RowLayout {
            visible: !panel.watching
            Label { Layout.fillWidth: true; text: qsTr("Automatic quality"); font.weight: Font.DemiBold }
            Toggle {
                id: automatic
                objectName: "autoQuality"
                checked: panel.sessionCall.automaticQuality
                Accessible.name: qsTr("Automatic quality")
                onClicked: panel.sessionCall.automaticQuality = checked
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: panel.theme.textMuted
            font.pixelSize: 13
            text: panel.watching ? qsTr("The server adjusts this shared stream using viewer feedback.")
                : panel.sessionCall.automaticQuality ? qsTr("Adjust video to network conditions and the processing speed of both devices.")
                : qsTr("Keep a fixed video target even when the connection is busy.")
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: panel.theme.border }
        RowLayout {
            Label {
                Layout.fillWidth: true
                font.weight: Font.DemiBold
                text: panel.watching ? qsTr("Viewer limit") : panel.sessionCall.automaticQuality ? qsTr("Video limit") : qsTr("Video target")
            }
            Label { text: panel.sessionCall.bandwidthKbps + " kbps"; color: panel.theme.accent; font.weight: Font.DemiBold }
        }
        ValueSlider {
            id: limit
            objectName: "videoLimit"
            Layout.fillWidth: true
            from: panel.sessionCall.bandwidthMinKbps
            to: panel.sessionCall.bandwidthMaxKbps
            value: panel.sessionCall.bandwidthKbps
            stepSize: 100
            onMoved: panel.sessionCall.bandwidthKbps = value
            Accessible.name: qsTr("Video bitrate in kilobits per second")
        }
        Label {
            Layout.fillWidth: true
            text: panel.watching
                ? (panel.stats.receivedWidth > 0 ? qsTr("Receiving %1 × %2").arg(panel.stats.receivedWidth).arg(panel.stats.receivedHeight) : qsTr("Waiting for video"))
                : qsTr("Target  %1 × %2  ·  %3 fps  ·  %4 kbps").arg(panel.stats.width).arg(panel.stats.height).arg(panel.stats.fps).arg(panel.stats.target)
            color: panel.theme.textMuted
            font.pixelSize: 13
        }
    }

    component Metric: Rectangle {
        id: box
        required property string label
        required property string reading
        Layout.fillWidth: true
        Layout.preferredWidth: 106
        implicitHeight: 74
        radius: panel.theme.radiusSm
        color: panel.theme.surfaceAlt
        Column {
            anchors.centerIn: parent
            spacing: 5
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: panel.stats.valid ? box.reading : "—"
                font.pixelSize: 16; font.weight: Font.DemiBold
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: box.label; font.pixelSize: 12; color: panel.theme.textMuted
            }
        }
    }
}
