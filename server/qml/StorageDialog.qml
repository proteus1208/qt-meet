import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "theme"
import "components"

AppDialog {
    id: panel
    objectName:"storageDialog"
    readonly property Theme theme:Theme {}
    property bool loading:false
    property bool saving:false
    property string error
    parent:Overlay.overlay
    anchors.centerIn:parent
    width:Math.min(510,parent.width-24)
    height:Math.min(582,parent.height-24)
    padding:22
    modal:true
    background:PanelSurface {}
    onAboutToShow: {
        saving=false; loading=true; error=""
        Admin.manageAccount(0,{op:"STATUS"})
    }
    Connections {
        target:Admin
        function onRunningChanged() { panel.close() }
        function onAccountReady(uid,data) {
            if (uid || !panel.visible || (!panel.saving && !panel.loading)) return
            const sent=panel.saving
            panel.saving=false; panel.loading=false
            if (data.error) { panel.error=data.error; return }
            if (sent) { panel.close(); return }
            free.text=String(data.storageFree/1e9)
            premium.text=String(data.storagePremium/1e9)
            days.text=String(data.meetingDays)
            grace.text=String(data.graceHours)
            automatic.checked=!!data.cleanupAuto
        }
    }
    component Limit: Field {
        Layout.preferredWidth:130
        property real bytes: Math.round(Number(text)*1e9)
        validator:RegularExpressionValidator { regularExpression:/[0-9]{1,6}(\.[0-9]{1,9})?/ }
    }
    contentItem:ColumnLayout {
        spacing:14
        Label { text:qsTr("Storage limits"); font.pixelSize:22; font.bold:true }
        ScrollView {
            id:scroll
            Layout.fillWidth:true; Layout.fillHeight:true; clip:true
            contentWidth:availableWidth
            ColumnLayout {
                width:scroll.availableWidth-10; spacing:10
                enabled:!panel.saving && !panel.loading
                Label {
                    Layout.fillWidth:true; wrapMode:Text.Wrap; color:panel.theme.textMuted
                    text:qsTr("A file must fit the account limit. New uploads remove the oldest files when space runs out. Captions and removal dates stay in chat.")
                }
                GridLayout {
                    columns:2; rowSpacing:8; Layout.fillWidth:true
                    Label { text:qsTr("Standard account (GB)"); Layout.fillWidth:true }
                    Limit { id:free; objectName:"storageFreeGB" }
                    Label { text:qsTr("Premium account (GB)") }
                    Limit { id:premium; objectName:"storagePremiumGB" }
                }
                Rectangle { Layout.fillWidth:true; implicitHeight:1; color:panel.theme.border }
                Toggle { id:automatic; text:qsTr("Automatic cleanup every 15 minutes") }
                GridLayout {
                    columns:2; rowSpacing:8; Layout.fillWidth:true
                    Label { text:qsTr("Keep meeting files after end (days)"); Layout.fillWidth:true }
                    Field { id:days; Layout.preferredWidth:130; validator:IntValidator { bottom:1; top:36500 } }
                    Label { text:qsTr("Unused uploads and partial files (hours)") }
                    Field { id:grace; Layout.preferredWidth:130; validator:IntValidator { bottom:1; top:87600 } }
                }
                Label {
                    Layout.fillWidth:true; wrapMode:Text.Wrap; color:panel.theme.textMuted
                    text:qsTr("Manual cleanup follows these periods. Upload limits always apply. Network resets leave storage unchanged.")
                }
            }
        }
        Label { visible:!!panel.error; Layout.fillWidth:true; color:panel.theme.danger; text:panel.error; wrapMode:Text.Wrap }
        RowLayout {
            Layout.alignment:Qt.AlignRight
            ActionButton { text:qsTr("Cancel"); kind:"quiet"; onClicked:panel.close() }
            ActionButton {
                objectName:"saveStorage"; text:qsTr("Save limits"); kind:"primary"
                enabled:!panel.loading && !panel.saving && free.acceptableInput && premium.acceptableInput &&
                        free.bytes>0 && premium.bytes>0 && days.acceptableInput && grace.acceptableInput
                onClicked: {
                    panel.saving=true
                    Admin.manageAccount(0,{op:"STORAGE",storageFree:String(free.bytes),storagePremium:String(premium.bytes),
                                        meetingDays:days.text,graceHours:grace.text,cleanupAuto:automatic.checked?1:0})
                }
            }
        }
    }
}
