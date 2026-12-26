import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import "components"
import "theme"

ColumnLayout {
    id: page
    objectName: "planSettings"
    required property var controller
    readonly property Theme theme: Theme {}
    readonly property var dataSet: controller.planState
    readonly property bool ready: !!dataSet.price && !controller.busy
    property string editing: ""
    property string problem: ""
    spacing: 12

    function commit(key, value) {
        if (!ready || !key) return
        const s=dataSet
        editing=""
        problem=""
        if (Number(s[key])===value) return
        if (key.startsWith("xp")) {
            const rates={op:"XP_RATES",xpHour:s.xpHour,xpGB:s.xpGB,xpCoin:s.xpCoin}
            rates[key]=value
            controller.submit(rates)
            return
        }
        const cmd={op:"PLANS",price:s.price,resetPrice:s.resetPrice,bytes:s.monthlyBytes,
            premiumBytes:s.premiumBytes,storageFree:s.storageFree,storagePremium:s.storagePremium,
            freePins:s.freePins,premiumPins:s.premiumPins,freeBadge:Number(s.freeBadge),
            premiumBadge:Number(s.premiumBadge),premiumFrame:Number(s.premiumFrame)}
        cmd[key==="monthlyBytes" ? "bytes" : key]=value
        for (const field of ["bytes","premiumBytes","storageFree","storagePremium"]) cmd[field]=String(cmd[field])
        controller.submit(cmd)
    }
    component Cell: Rectangle {
        id: cell
        property string key: ""
        property string caption: ""
        property string unit: ""
        property bool choice: false
        property bool unlimited: false
        property bool paid: false
        readonly property bool editing: !!key && page.editing===key
        readonly property double factor: unit==="GB" ? 1e9 : 1
        readonly property double value: Number(page.dataSet[key]??0)
        readonly property double maxValue: factor>1 ? 9000000 : key.startsWith("xp") ? 100000 : key.endsWith("Pins") ? 1000000 : 1e9
        objectName:"plan-"+key
        Layout.fillWidth:true; Layout.preferredWidth:1; Layout.preferredHeight:46
        color: editing || hover.hovered && !!key ? page.theme.surfaceHover :
               paid ? Qt.tint(page.theme.surface,"#166855ee") : page.theme.surface
        radius:6
        function beginEdit() {
            if (!page.ready || !key) return
            if (choice) { page.commit(key,Number(!value)); return }
            page.editing=key
            input.text=unlimited && value<0 ? "" : String(value/factor)
            input.forceActiveFocus()
            input.selectAll()
        }
        function save() {
            if (!editing) return
            const raw=input.text.trim()
            if (raw==="" && unlimited) return page.commit(key,-1)
            const v=Number(raw)
            if (!raw || !isFinite(v) || v>maxValue || v<(unlimited ? 0 : 1/factor) || (factor===1 && !Number.isInteger(v))) {
                page.problem=qsTr("Check the value for %1.").arg(key)
                page.editing=""
                return
            }
            page.commit(key,Math.round(v*factor))
        }
        Label {
            anchors.centerIn:parent; visible:!cell.editing
            font.weight:Font.DemiBold; color:cell.paid ? page.theme.accent : page.theme.text
            text:cell.caption || (!page.dataSet.price ? "…" : cell.choice ? (cell.value ? qsTr("Yes") : qsTr("No")) :
                cell.value<0 ? qsTr("Unlimited") : (cell.value/cell.factor)+" "+cell.unit)
        }
        HoverHandler { id:hover; cursorShape:cell.key ? Qt.PointingHandCursor : Qt.ArrowCursor }
        TapHandler { enabled: !cell.editing && !!cell.key; onTapped:cell.beginEdit() }
        Field {
            id:input; visible:cell.editing
            anchors.fill:parent; anchors.margins:2
            horizontalAlignment:Text.AlignHCenter
            placeholderText:cell.unlimited ? qsTr("Unlimited") : ""
            onEditingFinished:cell.save()
            Keys.onEscapePressed:page.editing=""
        }
    }
    Label { text:qsTr("Plans & limits"); font.pixelSize:19; font.weight:Font.DemiBold }
    Rectangle {
        Layout.fillWidth:true; implicitHeight:table.implicitHeight+12; radius:13
        gradient:Gradient {
            orientation:Gradient.Horizontal
            GradientStop {position:0; color:Qt.alpha(page.theme.accent,.36)}
            GradientStop {position:1; color:Qt.alpha("#9676ff",.62)}
        }
        ColumnLayout {
            id:table; x:6; y:6; width:parent.width-12; spacing:1
            Repeater {
                model:[
                    [qsTr("Every 30 days"),"", "", "",qsTr("Normal"),qsTr("Premium")],
                    [qsTr("Subscription"),"", "price",qsTr("credits"),qsTr("Free")],
                    [qsTr("Early data reset"),"resetPrice","",qsTr("credits"),"", "—"],
                    [qsTr("Network allowance"),"monthlyBytes","premiumBytes","GB","","",true],
                    [qsTr("Attachment storage"),"storageFree","storagePremium","GB"],
                    [qsTr("Pinned chats"),"freePins","premiumPins","","","",true],
                    [qsTr("Name emoji"),"freeBadge","premiumBadge","","","",false,true],
                    [qsTr("Avatar frame"),"","premiumFrame","",qsTr("No"),"",false,true]
                ]
                delegate: RowLayout {
                    id:line
                    required property var modelData
                    required property int index
                    Layout.fillWidth:true; spacing:1
                    Rectangle {
                        Layout.fillWidth:true; Layout.preferredWidth:1; Layout.preferredHeight:46
                        radius:6; color:page.theme.surfaceAlt
                        Label {
                            anchors.fill:parent; anchors.leftMargin:14; anchors.rightMargin:4
                            verticalAlignment:Text.AlignVCenter; wrapMode:Text.Wrap
                            text:line.modelData[0]; color:page.theme.text
                            font.weight:line.index ? Font.Medium : Font.Bold
                        }
                    }
                    Cell {key:line.modelData[1]; unit:line.modelData[3]; caption:line.modelData[4]||""; unlimited:!!line.modelData[6]; choice:!!line.modelData[7]}
                    Cell {key:line.modelData[2]; unit:line.modelData[3]; caption:line.modelData[5]||""; paid:true; unlimited:!!line.modelData[6]; choice:!!line.modelData[7]}
                }
            }
        }
    }
    Label {
        Layout.fillWidth:true; wrapMode:Text.Wrap; color:page.theme.textMuted
        text:qsTr("Click a value to edit. Enter saves, Esc cancels. Clear a network or pin limit for unlimited use. Members approve price increases before renewal.")
    }
    RowLayout {
        Label { text:qsTr("Activity levels"); font.pixelSize:18; font.weight:Font.DemiBold; Layout.fillWidth:true }
        Label { text:qsTr("Preview level") }
        SpinBox { id:preview; from:1; to:10000; value:3; editable:true; implicitWidth:140 }
    }
    RowLayout {
        Layout.fillWidth:true
        Cell { key:"xpHour"; unit:qsTr("XP / chat hour") }
        Cell { key:"xpGB"; unit:qsTr("XP / GB") }
        Cell { key:"xpCoin"; unit:qsTr("XP / coin") }
    }
    Label {
        Layout.fillWidth:true; wrapMode:Text.Wrap; color:page.theme.accent
        function units(rate) { return Math.ceil(preview.value*10000/rate)/100 }
        text:!page.dataSet.price ? "" : qsTr("Level %1 → %2    ·    %3 XP    ·    %4 hours, %5 GB or %6 coins")
            .arg(preview.value).arg(preview.value+1).arg(preview.value*100)
            .arg(units(page.dataSet.xpHour)).arg(units(page.dataSet.xpGB)).arg(units(page.dataSet.xpCoin))
    }
    Label {
        Layout.fillWidth:true; wrapMode:Text.Wrap; color:page.theme.textMuted
        text:qsTr("Each step costs 100 × the current level. Active chat time, metered traffic, purchases and fees add up. Rates apply to past usage too.")
    }
    Label {
        Layout.fillWidth:true; visible:!!text; wrapMode:Text.Wrap
        color:page.problem || controller.failed ? page.theme.danger : page.theme.success
        text:page.problem || (["PLANS","XP_RATES"].includes(controller.operation) ? controller.feedback : "")
    }
}
