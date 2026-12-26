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
        const interval = peak / 4
        const unit = Math.pow(10, Math.floor(Math.log10(interval)))
        return 4 * unit * [1, 2, 2.5, 5, 10].find(v => v * unit >= interval)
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
        Item {
            id: plot
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: 3
            Layout.bottomMargin: 3
            readonly property int ticks: height < 76 ? 2 : 4
            readonly property real factor: card.scaleMax >= 1000 ? 0.001 : card.scaleMax < 1 ? 1000 : 1
            readonly property string unit: factor === 1000 ? "kbps" : factor < 1 ? "Gbps" : "Mbps"
            Repeater {
                model: plot.ticks + 1
                Label {
                    required property int index
                    objectName: "bandwidthTick" + index
                    width: 72
                    horizontalAlignment: Text.AlignRight
                    y: Math.round(2 + (plot.height - 4) * index / plot.ticks - height / 2)
                    font.pixelSize: 11
                    color: card.theme.textMuted
                    text: Number((card.scaleMax * plot.factor * (1 - index / plot.ticks)).toFixed(3))
                          + (index === 0 ? " " + plot.unit : "")
                }
            }
            Canvas {
                id: chart
                anchors.fill: parent
                anchors.leftMargin: 82
                Connections { target: card.theme; function onDarkChanged() { chart.requestPaint() } }
                Connections { target: Admin; function onNetworkChanged() { chart.requestPaint() } }
                MouseArea {
                    id:pointer; anchors.fill:parent; hoverEnabled:true; acceptedButtons:Qt.NoButton
                    readonly property var sample:{
                        const t=card.latest.time-(1-mouseX/Math.max(1,width))*60000
                        return card.samples.reduce((a,s)=>!a || Math.abs(s.time-t)<Math.abs(a.time-t)?s:a,null)
                    }
                    Rectangle {
                        visible:pointer.containsMouse && !!pointer.sample && x>=0
                        x:parent.width*(1-(card.latest.time-(pointer.sample?.time||0))/60000)
                        width:1; height:parent.height; color:Qt.alpha(card.theme.text,.44)
                        Repeater {
                            model:["rx","tx"]
                            Rectangle {
                                required property string modelData
                                x:-4.5; y:chart.height-7-(chart.height-4)*(pointer.sample?.[modelData]||0)/card.scaleMax
                                width:10; height:10; radius:5; border.width:2; border.color:card.theme.surface
                                color:modelData==="rx"?card.theme.success:card.theme.accent
                            }
                        }
                    }
                    ToolTip.visible:containsMouse && !!sample
                    ToolTip.text:sample?"↓ "+card.rate(sample.rx)+"    ↑ "+card.rate(sample.tx):""
                }
                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.clearRect(0,0,width,height)
                    ctx.lineWidth = 1
                    ctx.strokeStyle = card.theme.border
                    ctx.beginPath()
                    ctx.moveTo(0.5,2.5)
                    ctx.lineTo(0.5,height-1.5)
                    for (let line = 0; line <= plot.ticks; ++line) {
                        const y = Math.round(2 + (height - 4)*line/plot.ticks) + 0.5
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
        }
        RowLayout {
            Layout.leftMargin: 82
            Label { text: qsTr("60 s ago"); font.pixelSize: 11; color: card.theme.textDim }
            Item { Layout.fillWidth: true }
            Label {
                text: !Admin.networkAvailable ? qsTr("No active network adapter")
                      : qsTr("All applications")
                font.pixelSize: 11; color: card.theme.textMuted
            }
            Item { Layout.fillWidth: true }
            Label { text: qsTr("Now"); font.pixelSize: 11; color: card.theme.textDim }
        }
    }
}
