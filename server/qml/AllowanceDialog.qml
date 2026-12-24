import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "theme"
import "components"

Dialog {
    id: dialog
    objectName:"allowanceDialog"
    readonly property Theme theme:Theme {}
    property int mask:0
    property bool saving:false
    property bool loading:false
    property string feedback
    parent:Overlay.overlay
    anchors.centerIn:parent
    width: Math.min(520,parent.width-24)
    height:Math.min(594,parent.height-24)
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
            const sent=dialog.saving
            dialog.saving=false; dialog.loading=false
            if (data.error) { dialog.feedback=data.error; return }
            if (sent) { dialog.close(); return }
            gb.text=data.monthlyBytes<0 ? "" : String(data.monthlyBytes/1e9)
            price.text=String(data.resetPrice)
            dialog.mask=Number(data.freeMask)
        }
    }
    contentItem:ColumnLayout {
        spacing:14
        Label { text:qsTr("Network allowance"); font.pixelSize:22; font.bold:true }
        ScrollView {
            id:scroll
            Layout.fillWidth:true; Layout.fillHeight:true
            contentWidth:availableWidth; clip:true
            ColumnLayout {
                width:scroll.availableWidth-10; spacing:8
                enabled:!dialog.saving && !dialog.loading
                Label {
                    text:qsTr("One shared allowance per free account. Each cycle lasts 30 days. Resetting early starts a new cycle. Premium is unlimited.")
                    color:dialog.theme.textMuted; Layout.fillWidth:true; wrapMode:Text.Wrap
                }
                RowLayout {
                    Label { text:qsTr("Data per cycle (GB)"); Layout.fillWidth:true }
                    Field {
                        id:gb; objectName:"cycleGB"; Layout.preferredWidth:135
                        placeholderText:qsTr("Unlimited")
                        validator:RegularExpressionValidator { regularExpression:/[0-9]{1,6}(\.[0-9]{1,9})?/ }
                    }
                }
                RowLayout {
                    Label { text:qsTr("Reset price in credits"); Layout.fillWidth:true }
                    Coin {}
                    Field {
                        id:price; objectName:"resetPrice"; Layout.preferredWidth:135
                        validator:IntValidator { bottom:1; top:1000000000 }
                    }
                }
                Rectangle { Layout.fillWidth:true; height:1; color:dialog.theme.border }
                Label { text:qsTr("Free traffic"); font.weight:Font.DemiBold; font.pixelSize:16 }
                Toggle { text:qsTr("Admin chat · Always free"); checked:true; enabled:false }
                Repeater {
                    model:[qsTr("Chat and attachments"),qsTr("Folder downloads and video"),qsTr("Channels"),qsTr("Calls and meetings")]
                    Toggle {
                        required property int index
                        required property string modelData
                        text:modelData; checked:!!(dialog.mask & (1<<index))
                        onToggled:dialog.mask=checked ? dialog.mask | (1<<index) : dialog.mask & ~(1<<index)
                    }
                }
                Label {
                    text:qsTr("Sign-in and status updates are always free.")
                    color:dialog.theme.textMuted; Layout.fillWidth:true; wrapMode:Text.Wrap
                }
            }
        }
        Label { visible:!!dialog.feedback; text:dialog.feedback; color:dialog.theme.danger; Layout.fillWidth:true; wrapMode:Text.Wrap }
        RowLayout {
            Layout.alignment:Qt.AlignRight
            ActionButton { text:qsTr("Cancel"); kind:"quiet"; onClicked:dialog.close() }
            ActionButton {
                objectName:"saveAllowance"; text:qsTr("Save allowance"); kind:"primary"
                enabled:!dialog.saving && !dialog.loading && price.acceptableInput && (!gb.text || gb.acceptableInput)
                onClicked: {
                    dialog.saving=true
                    Admin.manageAccount(0,{op:"ALLOWANCE",bytes:gb.text ? String(Math.round(Number(gb.text)*1e9)) : "-1",resetPrice:Number(price.text),freeMask:dialog.mask})
                }
            }
        }
    }
}
