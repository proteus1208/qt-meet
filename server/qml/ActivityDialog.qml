import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "theme"
import "components"

Item {
    id: panel
    objectName: "activityDialog"
    property int creditIndex:-1
    readonly property Theme theme: Theme {}
    property int days: 1
    property var dataSet: ({rows:[]})
    property bool busy: false
    readonly property var metrics: [
        {field:"requests",title:qsTr("Requests"),ink:theme.accent},
        {field:"bytes",title:qsTr("Network usage"),ink:theme.success},
        {field:"active",title:qsTr("Peak active users"),ink:theme.dark?"#b8a1ff":"#7551bc"},
        {field:"errorPercent",title:qsTr("Error rate"),ink:theme.danger},
        {field:"circulation",title:qsTr("Credits in circulation"),ink:theme.accent},
        {field:"issued",title:qsTr("Credits added"),ink:theme.success},
        {field:"spent",title:qsTr("Credits spent"),ink:theme.accent},
        {field:"fees",title:qsTr("Transfer fees"),ink:theme.accent},
        {field:"premium",title:qsTr("Premium subscriptions"),ink:theme.accent},
        {field:"gifts",title:qsTr("Gift purchases"),ink:theme.accent},
        {field:"resets",title:qsTr("Usage resets"),ink:theme.accent}
    ]
    function format(field, value) {
        let n=Number(value)||0
        if (field==="errorPercent") return n.toFixed(2)+"%"
        if (field!=="bytes") return n.toLocaleString(Qt.locale(),"f",["active","requests"].includes(field)?0:2)
        const units=["B","KB","MB","GB","TB"]
        let u=0
        while(n>=1024 && u<4) { n/=1024; ++u }
        return n.toFixed(u?1:0)+" "+units[u]
    }
    function updateCounts(force) {
        if (!visible) return
        busy=true
        Admin.requestActivity(days,!!force)
    }
    Connections {
        target:Admin
        function onActivityReady(period,result) {
            if (period===panel.days) { panel.dataSet=result; panel.busy=false }
        }
        function onRunningChanged() { Qt.callLater(panel.updateCounts,true) }
    }
    Component.onCompleted:updateCounts(false)
    onVisibleChanged: if (visible) updateCounts(false); else expanded.hide()
    onDaysChanged:updateCounts(false)
    Timer { running: panel.visible; repeat:true; interval:60000; onTriggered:panel.updateCounts(false) }

    component Chart: Rectangle {
        id:card
        required property int metric
        property bool large:false
        readonly property var item:panel.metrics[metric]
        readonly property var points:panel.dataSet.rows || []
        readonly property real ceiling: {
            let v=1
            for(const row of points) v=Math.max(v,row[item.field]||0)
            const q=Math.pow(10,Math.floor(Math.log10(v)))
            return Math.ceil(v/q)*q
        }
        radius:panel.theme.radius; color:panel.theme.surface; border.color:panel.theme.border
        ColumnLayout {
            anchors.fill:parent; anchors.margins:16; spacing:3
            RowLayout {
                Layout.fillWidth:true
                Label { text:card.item.title; color:panel.theme.textMuted; font.pixelSize:14; Layout.fillWidth:true }
                Label { text:panel.format(card.item.field,card.metric>=4 ? panel.dataSet.coins?.[card.item.field] : panel.dataSet[card.item.field]); font.pixelSize:card.large?28:20; font.weight:Font.DemiBold; color:card.item.ink }
            }
            Canvas {
                id:plot
                Layout.fillWidth:true; Layout.fillHeight:true
                readonly property int axisX:64
                readonly property real w:Math.max(1,width-axisX-24)
                readonly property real h:Math.max(1,height-40)
                readonly property color ink:card.item.ink
                readonly property var rows:card.points
                readonly property int steps:Math.min(4,Math.max(1,Math.floor(h/32)),card.ceiling)
                readonly property int cols:Math.min(rows.length-1,Math.max(1,Math.floor(w/91)))
                Repeater {
                    model:plot.steps+1
                    Label {
                        required property int index
                        x:0; y:Math.round(12+plot.h*(1-index/plot.steps)-height/2)
                        width:plot.axisX-8; font.pixelSize:11; color:panel.theme.textDim
                        horizontalAlignment:Text.AlignRight
                        fontSizeMode:Text.HorizontalFit; minimumPixelSize:9
                        text:panel.format(card.item.field,card.ceiling*index/plot.steps)
                    }
                }
                Repeater {
                    model:plot.cols+1
                    Label {
                        required property int index
                        readonly property int sample:plot.cols?Math.round(index*(plot.rows.length-1)/plot.cols):0
                        text:plot.rows[sample]?.label || ""; font.pixelSize:11; color:panel.theme.textDim
                        x:Math.round(plot.axisX+sample*plot.w/Math.max(1,plot.rows.length-1)-width/2)
                        y:plot.h+20
                    }
                }
                onInkChanged:requestPaint()
                onRowsChanged:requestPaint()
                onWidthChanged:requestPaint()
                onHeightChanged:requestPaint()
                onPaint:{
                    const ctx=getContext("2d")
                    ctx.reset()
                    const n=rows.length
                    if (!n || height<50) return
                    const dx=w/Math.max(1,n-1)
                    ctx.strokeStyle=panel.theme.border
                    for(let i=0;i<=steps;i++) {
                        const y=12+h*(1-i/steps)
                        ctx.beginPath();ctx.moveTo(axisX,y);ctx.lineTo(axisX+w,y);ctx.stroke()
                    }
                    ctx.beginPath()
                    for(let a=0;a<n;a++) {
                        const py=12+h*(1-(rows[a][card.item.field]||0)/card.ceiling)
                        if (!a) ctx.moveTo(axisX,py)
                        else ctx.lineTo(axisX+a*dx,py)
                        if (n===1) ctx.lineTo(axisX+w,py)
                    }
                    ctx.strokeStyle=ink;ctx.lineWidth=2;ctx.lineJoin="round";ctx.stroke()
                    const grad=ctx.createLinearGradient(0,12,0,h+12)
                    grad.addColorStop(0,Qt.alpha(ink,.26));grad.addColorStop(1,Qt.alpha(ink,.015))
                    ctx.lineTo(axisX+w,h+12);ctx.lineTo(axisX,h+12);ctx.closePath()
                    ctx.fillStyle=grad;ctx.fill()
                }
            }
        }
        MouseArea {
            id:pointer; anchors.fill:parent; hoverEnabled:true; cursorShape:Qt.PointingHandCursor
            readonly property point origin:plot.mapToItem(pointer,0,0)
            readonly property real offset:Math.min(plot.w,Math.max(0,mouseX-origin.x-plot.axisX))
            readonly property int idx: Math.round(offset/plot.w*(card.points.length-1))
            readonly property bool over:containsMouse && mouseY>=origin.y+12 && mouseY<=origin.y+12+plot.h &&
                mouseX>=origin.x+plot.axisX && mouseX<=origin.x+plot.axisX+plot.w && !!card.points[idx]
            Rectangle {
                visible:pointer.over
                width:1; height:plot.h; y:pointer.origin.y+12
                x:pointer.origin.x+plot.axisX+(card.points.length<2 ? pointer.offset : pointer.idx*plot.w/(card.points.length-1))
                color:Qt.alpha(panel.theme.text,.43)
                Rectangle {
                    width:10; height:10; radius:5; x:-4.5
                    y:plot.h*(1-Number(card.points[pointer.idx]?.[card.item.field]||0)/card.ceiling)-5
                    color:plot.ink; border.color:panel.theme.surface; border.width:2
                }
            }
            Rectangle {
                visible:pointer.over
                width:reading.implicitWidth+20; height:28
                x:Math.min(parent.width-width-8,pointer.mouseX+8)
                y:Math.max(8,pointer.mouseY-height-8)
                radius:7; color:panel.theme.surfaceAlt; border.color:panel.theme.border
                Label {
                    id:reading; anchors.centerIn:parent; font.pixelSize:12
                    text:card.points[pointer.idx]?card.points[pointer.idx].label+"  ·  "+panel.format(card.item.field,card.points[pointer.idx][card.item.field]):""
                    color:panel.theme.text
                }
            }
            onDoubleClicked: {
                if (card.large) expanded.hide()
                else { bigChart.metric=card.metric; expanded.showFullScreen() }
            }
        }
    }
    ColumnLayout {
        anchors.fill:parent; spacing:12
        RowLayout {
            Layout.fillWidth:true; spacing:4
            Repeater {
                model:[1,7,30,365,0]
                ActionButton {
                    required property int index
                    required property int modelData
                    text:[qsTr("Today"),qsTr("Week"),qsTr("Month"),qsTr("Year"),qsTr("All time")][index]
                    kind:panel.days===modelData?"selected":"quiet"
                    onClicked:panel.days=modelData
                }
            }
            Item { Layout.fillWidth:true }
            BusyIndicator { running:panel.busy; visible:running; Layout.preferredHeight:30; Layout.preferredWidth:30 }
            ActionButton { text:panel.width>700?qsTr("Refresh"):""; glyph:"refresh"; hint:qsTr("Recalculate now"); enabled:!panel.busy; onClicked:panel.updateCounts(true) }
        }
        RowLayout {
            Layout.fillWidth:true
            ColumnLayout {
                Layout.fillWidth:true; spacing:4
                Label { text:qsTr("Most active user"); color:panel.theme.textMuted }
                Label {
                    Layout.fillWidth:true; elide:Text.ElideRight; font.weight:Font.DemiBold
                    text:panel.dataSet.top ? qsTr("@%1 · %2 requests").arg(panel.dataSet.top).arg(panel.dataSet.topRequests):qsTr("No user activity")
                }
            }
            ActionButton { glyph:"activity"; text:qsTr("Usage"); kind:panel.creditIndex<0?"selected":"quiet"; onClicked:panel.creditIndex=-1 }
            ActionButton { glyph:"coin"; text:qsTr("Credit trends"); kind:panel.creditIndex>=0?"selected":"quiet"; onClicked:panel.creditIndex=0 }
        }
        Rectangle {
            Layout.fillWidth:true
            implicitHeight:82; radius:12
            color:panel.theme.surface; border.color:panel.theme.border
            readonly property var stats:panel.dataSet.coins || ({})
            id:ledger
            RowLayout {
                anchors.fill:parent; anchors.margins:12; spacing:8
                Repeater {
                    model:["circulation","issued","spent","fees","premium","gifts","resets"]
                    ColumnLayout {
                        required property int index
                        required property string modelData
                        Layout.fillWidth:true; spacing:5
                        TapHandler { onTapped:panel.creditIndex=index }
                        HoverHandler { id:metricHover; cursorShape:Qt.PointingHandCursor }
                        Label {
                            color:index===panel.creditIndex || metricHover.hovered ? panel.theme.accent : panel.theme.textMuted; font.pixelSize:12
                            text:[qsTr("Total coins"),qsTr("Added"),qsTr("Spent"),qsTr("Fees"),qsTr("Premium"),qsTr("Gifts"),qsTr("Resets")][index]
                        }
                        RowLayout {
                            spacing:4
                            Coin { size:16; visible:index<3 }
                            Label {
                                Layout.fillWidth:true; Layout.minimumWidth:26; elide:Text.ElideRight
                                text:ledger.stats[modelData]===undefined ? "—" : Number(ledger.stats[modelData]).toLocaleString(Qt.locale(),"f",2)
                                font.weight:Font.DemiBold; color:index===panel.creditIndex ? panel.theme.accent : panel.theme.text
                                ToolTip.visible:metricHover.hovered; ToolTip.delay:450
                                ToolTip.text:qsTr("Show graph · %1").arg(panel.metrics[index+4].title)
                            }
                        }
                    }
                }
            }
        }
        GridLayout {
            Layout.fillWidth:true; Layout.fillHeight:true; columns:panel.creditIndex<0?2:1; rowSpacing:12; columnSpacing:12
            uniformCellWidths:true; uniformCellHeights:true
            Repeater {
                model:panel.creditIndex<0?[0,1,2,3]:[4+panel.creditIndex]
                Chart { required property int modelData; metric:modelData; Layout.fillWidth:true; Layout.fillHeight:true }
            }
        }
        Label {
            Layout.fillWidth:true; elide:Text.ElideRight; color:panel.theme.textDim; font.pixelSize:12
            ToolTip.visible:hoverInfo.hovered
            ToolTip.text:text
            HoverHandler { id:hoverInfo }
            readonly property string errors:Object.entries(panel.dataSet.reasons||{}).map(pair=>pair[0]+" × "+pair[1]).join("   ·   ")
            text:(errors ? errors+"   ·   " : "")+qsTr("%1 · %2 unexpected exits · Updated %3 · Double-click a graph for full screen")
                .arg(panel.days===1?qsTr("Hourly"):panel.days===0||panel.days===365?qsTr("Monthly"):qsTr("Daily")).arg(panel.dataSet.exits||0)
                .arg(panel.dataSet.calculated?Qt.formatTime(panel.dataSet.calculated,"hh:mm"):"—")
        }
    }
    Window {
        id:expanded; title:qsTr("Activity"); color:panel.theme.bg
        Shortcut { sequence:"Escape"; enabled:expanded.visible; onActivated:expanded.hide() }
        ColumnLayout {
            anchors.fill:parent; anchors.margins:24
            RowLayout {
                Label { text:qsTr("Server activity"); color:panel.theme.text; font.pixelSize:22; Layout.fillWidth:true }
                ActionButton { text:qsTr("Refresh"); enabled:!panel.busy; onClicked:panel.updateCounts(true) }
                ActionButton { text:qsTr("Exit full screen"); kind:"selected"; onClicked:expanded.hide() }
            }
            Chart { id:bigChart; metric:0; large:true; Layout.fillWidth:true; Layout.fillHeight:true }
        }
    }
}
