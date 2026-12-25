import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "theme"
import "components"

AppDialog {
    id: dialog
    objectName:"allowanceDialog"
    readonly property Theme theme:Theme {}
    signal rulesRequested()
    property bool saving:false
    property string initialValues
    readonly property string values:[gb.text,price.text,premium.text].join("|")
    property bool loading:false
    property string feedback
    parent:Overlay.overlay
    anchors.centerIn:parent
    width: Math.min(520,parent.width-24)
    height:Math.min(500,parent.height-24)
    padding:22; modal:true
    background:PanelSurface {}
    onAboutToShow: {
        feedback=""; loading=true; saving=false
        Admin.manageAccount(0,{op:"STATUS"})
    }
    Connections {
        target:Admin
        function onRunningChanged() { dialog.close() }
        function onAccountReady(uid,data) {
            if (uid || !dialog.visible || (!dialog.saving && !dialog.loading)) return
            if (data.adminCommand!==(dialog.saving ? "ALLOWANCE" : "STATUS")) return
            const sent=dialog.saving
            dialog.saving=false; dialog.loading=false
            if (data.error) { dialog.feedback=data.error; return }
            if (sent) { dialog.close(); return }
            gb.text=data.monthlyBytes<0 ? "" : String(data.monthlyBytes/1e9)
            price.text=String(data.resetPrice)
            premium.text=String(data.price)
            dialog.initialValues=dialog.values
        }
    }
    contentItem:ColumnLayout {
        spacing:14
        Label { text:qsTr("Pricing & usage"); font.pixelSize:22; font.bold:true }
        ScrollView {
            ScrollBar.vertical: ChatScrollBar {}
            id:scroll
            Layout.fillWidth:true; Layout.fillHeight:true
            contentWidth:availableWidth; clip:true
            ColumnLayout {
                width:scroll.availableWidth-10; spacing:8
                enabled:!dialog.saving && !dialog.loading
                Label {
                    text:qsTr("One shared allowance per free account. Each cycle lasts 30 days. Resetting early starts a new cycle. Compare plans in Pricing & gifts to change both tiers.")
                    color:dialog.theme.textMuted; Layout.fillWidth:true; wrapMode:Text.Wrap
                }
                RowLayout {
                    Label { text:qsTr("Premium · 30 days (credits)"); Layout.fillWidth:true }
                    Coin {}
                    Field {
                        id:premium; objectName:"premiumPrice"; Layout.preferredWidth:135
                        validator:IntValidator { bottom:1; top:1000000000 }
                    }
                }
                RowLayout {
                    Label { text:qsTr("Usage reset (credits)"); Layout.fillWidth:true }
                    Coin {}
                    Field {
                        id:price; objectName:"resetPrice"; Layout.preferredWidth:135
                        validator:IntValidator { bottom:1; top:1000000000 }
                    }
                }
                RowLayout {
                    Label { text:qsTr("Free plan · 30 days (GB)"); Layout.fillWidth:true }
                    Field {
                        id:gb; objectName:"cycleGB"; Layout.preferredWidth:135
                        placeholderText:qsTr("Unlimited")
                        validator:RegularExpressionValidator { regularExpression:/[0-9]{1,6}(\.[0-9]{1,9})?/ }
                    }
                }
                Rectangle { Layout.fillWidth:true; height:1; color:dialog.theme.border }
                ActionButton {
                    text:qsTr("Network usage rules"); glyph:"transfer"; Layout.fillWidth:true
                    enabled:!dialog.saving && !dialog.loading && dialog.initialValues===dialog.values
                    onClicked: { dialog.close(); dialog.rulesRequested() }
                }
                Label {
                    text:dialog.initialValues!==dialog.values ? qsTr("Save your changes before editing network usage rules.") :
                         qsTr("Choose which messages, attachments, streams and calls count toward the limit.")
                    color:dialog.theme.textMuted; Layout.fillWidth:true; wrapMode:Text.Wrap
                }
            }
        }
        Label { visible:!!dialog.feedback; text:dialog.feedback; color:dialog.theme.danger; Layout.fillWidth:true; wrapMode:Text.Wrap }
        RowLayout {
            Layout.alignment:Qt.AlignRight
            ActionButton { text:qsTr("Cancel"); kind:"quiet"; onClicked:dialog.close() }
            ActionButton {
                objectName:"saveAllowance"; text:qsTr("Save changes"); kind:"primary"
                enabled:!dialog.saving && !dialog.loading && premium.acceptableInput && price.acceptableInput && (!gb.text || gb.acceptableInput)
                onClicked: {
                    dialog.saving=true
                    Admin.manageAccount(0,{op:"ALLOWANCE",bytes:gb.text ? String(Math.round(Number(gb.text)*1e9)) : "-1",price:Number(premium.text),resetPrice:Number(price.text)})
                }
            }
        }
    }
}
