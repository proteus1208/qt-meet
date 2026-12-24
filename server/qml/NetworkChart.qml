import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "theme"

Rectangle {
    id: card
    objectName: "networkChart"
    readonly property Theme theme: Theme {}
    readonly property var samples: Admin.networkHistory
    readonly property var latest: samples.length ? samples[samples.length - 1] : ({rx: 0, tx: 0, time: 0})
    readonly property real scaleMax: {
        let peak = 0.001
        for (let row of samples) peak = Math.max(peak,row.rx,row.tx)
        let step = Math.pow(10,Math.floor(Math.log10(peak)))
        return Math.ceil(peak / step) * step
    }
    function rate(value) {
        if (!Admin.networkAvailable || !samples.length) return "—"
        return value < 1 ? (value * 1000).toFixed(1) + " kbps"
                         : value.toFixed(2) + " Mbps"
    }
    radius: theme.radius
    color: theme.surface
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            Label { text: qsTr("Host network"); color: card.theme.text; font.weight: Font.DemiBold; font.pixelSize: 15 }
            Item { Layout.fillWidth: true }
            Label { text: qsTr("↓  In  %1").arg(card.rate(card.latest.rx)); color: card.theme.success; font.weight: Font.DemiBold }
            Label { text: qsTr("↑  Out  %1").arg(card.rate(card.latest.tx)); color: card.theme.accent; font.weight: Font.DemiBold }
        }
        Canvas {
            id: chart
            Layout.fillWidth: true
            Layout.fillHeight: true
            Connections { target: Admin; function onNetworkChanged() { chart.requestPaint() } }
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.clearRect(0,0,width,height)
                ctx.lineWidth = 1
                ctx.strokeStyle = card.theme.border
                ctx.beginPath()
                for (let line = 0; line <= 4; ++line) {
                    const y = Math.round(2 + (height - 4)*line/4) + 0.5
                    ctx.moveTo(0,y)
                    ctx.lineTo(width,y)
                }
                ctx.stroke()
                ctx.lineWidth = 2
                ctx.lineJoin = "round"
                for (let field of ["rx","tx"]) {
                    ctx.strokeStyle = field === "rx" ? card.theme.success : card.theme.accent
                    ctx.beginPath()
                    let previous = -10000
                    for (let sample of card.samples) {
                        const x = width * (1 - (card.latest.time - sample.time) / 60000)
                        const y = height - 2 - (height - 4) * sample[field] / card.scaleMax
                        if (sample.time - previous > 2500) ctx.moveTo(x,y)
                        else ctx.lineTo(x,y)
                        previous = sample.time
                    }
                    ctx.stroke()
                }
            }
        }
        RowLayout {
            Label { text: qsTr("60 s ago"); font.pixelSize: 11; color: card.theme.textDim }
            Item { Layout.fillWidth: true }
            Label {
                text: !Admin.networkAvailable ? qsTr("No active network adapter")
                      : qsTr("All applications  ·  Scale %1").arg(card.rate(card.scaleMax))
                font.pixelSize: 11; color: card.theme.textMuted
            }
            Item { Layout.fillWidth: true }
            Label { text: qsTr("Now"); font.pixelSize: 11; color: card.theme.textDim }
        }
    }
}
