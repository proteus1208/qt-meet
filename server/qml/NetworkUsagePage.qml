import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "components"
import "theme"

ColumnLayout {
    id: page
    objectName: "networkUsagePage"
    readonly property Theme theme: Theme {}
    signal pricingRequested()
    property var saved: ({})
    property var draft: ({})
    property string pending: ""
    property string feedback
    property bool failed: false
    property real allowance: 0
    property real premiumAllowance:-1
    readonly property bool ready: Admin.running && !pending && Object.keys(saved).length>0
    readonly property int edits: Object.keys(saved).filter(key=>draft[key]!==saved[key]).length
    spacing: 14
    function refresh() {
        if (!visible || !Admin.running || pending || edits) return
        feedback=""
        pending="STATUS"
        Admin.manageAccount(0,{op:pending})
    }
    function setRule(key,count) {
        if (!ready || saved[key]===undefined) return
        const next=Object.assign({},draft)
        next[key]=count
        draft=next
        feedback=""
    }
    onVisibleChanged: if (visible) refresh()
    Connections {
        target: Admin
        function onRunningChanged() {
            page.saved={}; page.draft={}; page.pending=""; page.feedback=""
            page.refresh()
        }
        function onAccountReady(uid,data) {
            if (uid || !Admin.running) return
            if (!data.error && data.premiumBytes!==undefined) {
                page.allowance=Number(data.monthlyBytes)
                page.premiumAllowance=Number(data.premiumBytes)
            }
            if (!page.pending || data.adminCommand!==page.pending) return
            const writing=page.pending==="TRAFFIC"
            page.pending=""
            page.failed=!!data.error || !data.countedTraffic
            if (page.failed) { page.feedback=data.error || qsTr("Unable to load usage rules."); return }
            page.saved=data.countedTraffic
            page.draft=data.countedTraffic
            page.allowance=Number(data.monthlyBytes)
            page.feedback=writing ? qsTr("Rules saved") : ""
        }
    }
    RowLayout {
        Layout.fillWidth: true
        ColumnLayout {
            Layout.fillWidth: true; spacing: 4
            Label { text: qsTr("What counts toward the data limit?"); font.pixelSize: 19; font.weight: Font.DemiBold }
            Label {
                Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.theme.textMuted
                text: !Admin.running ? qsTr("Start the server to change network rules.") :
                      !Object.keys(page.saved).length ? qsTr("Free plan · 30-day cycle") :
                      (page.allowance<0 ? qsTr("Free plan · Unlimited") : qsTr("Free plan · %1 GB every 30 days").arg(page.allowance/1e9)) +
                      (page.premiumAllowance<0 ? qsTr("    /    Premium · Unlimited") : qsTr("    /    Premium · %1 GB every 30 days").arg(page.premiumAllowance/1e9))
            }
        }
        ActionButton {
            glyph: "coin"; text: qsTr("Pricing & usage"); enabled: Admin.running && !page.pending
            onClicked: page.pricingRequested()
        }
    }
    component Rule: RowLayout {
        id: row
        required property string key
        required property string caption
        required property string icon
        readonly property bool counted: page.draft[key]===true
        readonly property bool locked: key==="admin"
        Layout.fillWidth: true; Layout.preferredHeight: 48; spacing: 9
        Glyph { name: row.icon; size: 18; color: page.theme.textMuted }
        Label {
            Layout.fillWidth: true; text: row.caption; font.pixelSize: 13
            wrapMode: Text.Wrap; font.weight: Font.Medium
        }
        Label {
            text: row.locked ? qsTr("Always free") : page.saved[row.key]===undefined ? "—" : row.counted ? qsTr("Counted") : qsTr("Free")
            color: row.locked ? page.theme.textMuted : row.counted ? page.theme.accent : page.theme.success
            font.pixelSize: 12; font.weight: Font.DemiBold
        }
        Toggle {
            objectName: "count-"+row.key
            enabled: page.ready && !row.locked
            checked: !row.locked && row.counted
            Accessible.name: qsTr("Count %1 toward network usage").arg(row.caption)
            onToggled: page.setRule(row.key,checked)
        }
    }
    component RuleGroup: Rectangle {
        id: group
        required property string title
        default property alias services: contents.data
        Layout.fillWidth: true; Layout.preferredWidth: 1
        implicitHeight: contents.implicitHeight+28
        color: page.theme.surface; radius: 14; border.color: page.theme.border
        ColumnLayout {
            id: contents
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.margins: 14; spacing: 1
            Label { text: group.title; font.pixelSize: 16; font.weight: Font.DemiBold; Layout.bottomMargin: 10 }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: page.theme.border }
        }
    }
    ScrollView {
        ScrollBar.vertical: ChatScrollBar {}
        id: scroller
        Layout.fillHeight: true; Layout.fillWidth: true; clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: scroller.availableWidth-10; spacing: 13
            RowLayout {
                Layout.fillWidth: true; spacing: 12
                RuleGroup {
                    title: qsTr("Chat & attachments")
                    Rule { icon:"chat"; caption:qsTr("Text messages"); key:"messages" }
                    Rule { icon:"image"; caption:qsTr("Pictures"); key:"images" }
                    Rule { icon:"video"; caption:qsTr("Chat videos"); key:"videos" }
                    Rule { icon:"file"; caption:qsTr("Files & voice messages"); key:"files" }
                    Rule { icon:"lock"; caption:qsTr("Admin chat"); key:"admin" }
                }
                RuleGroup {
                    title: qsTr("Files, streams & calls")
                    Rule { icon:"play"; caption:qsTr("Folder videos"); key:"folderVideo" }
                    Rule { icon:"folder"; caption:qsTr("Other folder files"); key:"downloads" }
                    Rule { icon:"live"; caption:qsTr("Live channels"); key:"channels" }
                    Rule { icon:"phone"; caption:qsTr("Calls"); key:"calls" }
                    Rule { icon:"people"; caption:qsTr("Meetings"); key:"meetings" }
                }
            }
            Label {
                Layout.fillWidth: true; color: page.theme.textMuted; wrapMode: Text.Wrap
                text: qsTr("Turn a switch off to make that traffic free. Attachment rules apply to uploads and downloads. Changes affect future traffic only.")
            }
            RowLayout {
                Glyph { name: "lock"; size: 16; color: page.theme.success }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.theme.textMuted
                    text: qsTr("Admin chat, sign-in and status updates are always free, even after the limit is reached.")
                }
            }
        }
    }
    Rectangle { Layout.fillWidth: true; height: 1; color: page.theme.border }
    RowLayout {
        Layout.fillWidth: true
        Label {
            Layout.fillWidth: true; wrapMode: Text.Wrap
            text: page.pending ? qsTr("Working…") : page.feedback || (page.edits ? qsTr("Unsaved changes") : "")
            color: page.failed && page.feedback ? page.theme.danger : page.feedback ? page.theme.success : page.theme.textMuted
        }
        ActionButton { visible: page.failed && !page.edits; text: qsTr("Retry"); onClicked: page.refresh() }
        ActionButton {
            text: qsTr("Discard"); kind: "quiet"; enabled: page.ready && page.edits>0
            onClicked: { page.draft=page.saved; page.feedback="" }
        }
        ActionButton {
            objectName: "saveNetworkRules"; text: qsTr("Save rules"); kind: "primary"
            enabled: page.ready && page.edits>0
            onClicked: {
                page.pending="TRAFFIC"
                Admin.manageAccount(0,{op:page.pending,countedTraffic:page.draft})
            }
        }
    }
}
