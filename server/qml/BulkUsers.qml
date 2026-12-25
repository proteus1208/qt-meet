import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "theme"
import "components"

RowLayout {
    id:bulk
    readonly property Theme theme:Theme {}
    required property var rows
    property var selected:[]
    property var pending:[]
    property var owners:[]
    property string usernames
    property string operation
    property string feedback
    property bool busy:false
    readonly property bool all:rows.length>0 && rows.length===selected.length
    function toggle(id) {
        selected=selected.includes(id) ? selected.filter(n=>n!==id) : selected.concat([id])
        feedback=""
    }
    function request(action) {
        if (!Admin.running || busy || !selected.length) return
        pending=selected.slice()
        const lookup=new Set(pending)
        const names=rows.filter(row=>lookup.has(row.id)).map(row=>"@"+row.username)
        usernames=names.slice(0,4).join(", ")+(names.length>4 ? qsTr(" and %1 more").arg(names.length-4):"")
        operation=action; feedback=""; owners=[]
        if (action==="DELETE") execute("CHECK")
        else review.open()
    }
    function execute(action) {
        if (!pending.length || busy || !Admin.running) return
        busy=true
        Admin.bulkUsers(pending,action,owners)
    }
    onRowsChanged: {
        const ids=new Set(rows.map(row=>row.id))
        selected=selected.filter(id=>ids.has(id))
    }
    Connections {
        target:Admin
        function onRunningChanged() { bulk.busy=false; bulk.selected=[]; review.close(); bulk.feedback="" }
        function onBulkFinished(action,result) {
            bulk.busy=false
            if (result.error) { bulk.feedback=result.error; return }
            if (action==="CHECK") {
                bulk.owners=result.owners || []
                review.open()
                return
            }
            bulk.feedback=result.changed.length===1 ? qsTr("1 account updated") : qsTr("%1 accounts updated").arg(result.changed.length)
            bulk.selected=[]
        }
    }
    AppCheckBox {
        objectName:"allAccounts"
        checkState:bulk.all ? Qt.Checked : bulk.selected.length ? Qt.PartiallyChecked : Qt.Unchecked
        enabled:bulk.rows.length>0 && !bulk.busy
        Accessible.name:qsTr("Select all matching accounts")
        text:bulk.selected.length ? qsTr("%1 selected").arg(bulk.selected.length) : qsTr("Select all")
        onClicked:{ bulk.selected=bulk.all ? [] : bulk.rows.map(row=>row.id); bulk.feedback="" }
    }
    Label { text:bulk.feedback; Layout.fillWidth:true; wrapMode:Text.Wrap; color:bulk.theme.textMuted; textFormat:Text.PlainText }
    RowLayout {
        visible:bulk.selected.length>0
        enabled:!bulk.busy
        ActionButton { implicitHeight:34; text:qsTr("Activate"); onClicked:bulk.request("ACTIVATE") }
        ActionButton { implicitHeight:34; text:qsTr("Reset usage"); onClicked:bulk.request("RESET") }
        ActionButton { implicitHeight:34; objectName:"deleteUsers"; text:qsTr("Delete"); kind:"danger"; onClicked:bulk.request("DELETE") }
    }
    AppDialog {
        id:review; objectName:"bulkReview"
        parent:Overlay.overlay; anchors.centerIn:parent
        width:Math.min(parent.width-28,575)
        modal:true; padding:22
        background:PanelSurface {}
        contentItem:ColumnLayout {
            spacing:15
            Label {
                Layout.fillWidth:true; font.pixelSize:20; font.bold:true; wrapMode:Text.Wrap
                text:bulk.pending.length===1 ? (bulk.operation==="DELETE" ? qsTr("Delete account?") : bulk.operation==="ACTIVATE" ? qsTr("Activate account?") : qsTr("Reset usage?"))
                    : (bulk.operation==="DELETE" ? qsTr("Delete %1 accounts?") : bulk.operation==="ACTIVATE" ?
                     qsTr("Activate %1 accounts?") : qsTr("Reset usage for %1 accounts?")).arg(bulk.pending.length)
            }
            Label { text:bulk.usernames; textFormat:Text.PlainText; color:bulk.theme.accent; Layout.fillWidth:true; elide:Text.ElideRight }
            Label {
                Layout.fillWidth:true; wrapMode:Text.Wrap; color:bulk.theme.textMuted
                text:bulk.operation==="ACTIVATE" ? qsTr("Approve the selected accounts and remove their access restrictions.") :
                     bulk.operation==="RESET" ? qsTr("Restore the default allowance and start a new 30-day cycle today at no charge.") :
                     qsTr("This cannot be undone. Gifts return to server inventory, off sale. Message history remains in the audit log.")
            }
            Label { visible:bulk.owners.length>0; font.bold:true; text:qsTr("These groups and channels have selected owners") }
            ListView {
                visible:bulk.owners.length>0; Layout.fillWidth:true
                Layout.preferredHeight:Math.min(155,contentHeight); clip:true; model:bulk.owners
                ScrollBar.vertical: ChatScrollBar {}
                delegate:Label {
                    required property string modelData
                    width:ListView.view.width-12; textFormat:Text.PlainText; text:modelData; wrapMode:Text.Wrap
                    bottomPadding:6; color:bulk.theme.danger
                }
            }
            Flow {
                Layout.fillWidth:true; spacing:8
                ActionButton { text:qsTr("Cancel"); kind:"quiet"; onClicked:review.close() }
                ActionButton {
                    visible:bulk.owners.length>0; text:qsTr("Skip owners")
                    onClicked:{review.close(); bulk.execute("SKIP")}
                }
                ActionButton {
                    kind:bulk.operation==="DELETE" ? "danger":"primary"
                    text:bulk.owners.length>0 ? qsTr("Delete users and conversations") : bulk.operation==="DELETE" ? (bulk.pending.length===1 ? qsTr("Delete account") : qsTr("Delete accounts")) : qsTr("Confirm")
                    onClicked:{review.close(); bulk.execute(bulk.operation)}
                }
            }
        }
    }
}
