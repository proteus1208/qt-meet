import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "theme"
import "components"

AppDialog {
    id: root
    readonly property Theme theme: Theme {}
    property var person: ({})
    property var dataSet: ({})
    property bool busy: false
    property var change: ({})
    property string feedback
    property bool failed: false
    objectName: "manageWallet"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(590,parent.width-30)
    height: Math.min(600,parent.height-30)
    modal: true
    onClosed: busy=false
    title: qsTr("Account · @%1").arg(person.username || "")
    padding: 18
    background: PanelSurface {}
    function showUser(user) {
        person=user
        dataSet={}
        feedback=""
        amount.clear()
        days.text="30"
        open()
        apply({op:"STATUS"})
    }
    function apply(command) {
        if (busy || !Admin.running) return
        change=command
        busy=true
        feedback=""
        Admin.manageAccount(person.id,command)
    }
    function ask(command,question) {
        change=command
        prompt.text=question
        confirm.open()
    }
    Connections {
        target: Admin
        function onRunningChanged() { root.busy=false; root.close() }
        function onAccountReady(uid,payload) {
            if (uid!==root.person.id) return
            root.busy=false
            root.failed=!!payload.error
            root.feedback=payload.error || (root.change.op==="STATUS" ? "" : qsTr("Saved. A private notice was sent to this user."))
            if (root.failed) return
            root.dataSet=payload
            tag.text=payload.tag || ""
            if (root.change.op==="CREDIT") amount.clear()
        }
    }
    AppDialog {
        id: confirm
        objectName:"accountChange"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width:Math.min(424,parent.width-32)
        modal:true; padding:22
        background:PanelSurface {}
        contentItem:ColumnLayout {
            spacing:18
            Label { text:qsTr("Confirm account change"); font.pixelSize:19; font.weight:Font.DemiBold }
            Label { id:prompt; Layout.fillWidth:true; wrapMode:Text.Wrap; textFormat:Text.PlainText; color:root.theme.textMuted }
            RowLayout {
                Layout.alignment:Qt.AlignRight; spacing:8
                ActionButton { text:qsTr("Cancel"); kind:"quiet"; onClicked:confirm.reject() }
                ActionButton { text:qsTr("Confirm"); kind:"primary"; enabled:!root.busy; onClicked:confirm.accept() }
            }
        }
        onAccepted: root.apply(root.change)
    }
    contentItem: ColumnLayout {
        spacing: 12
        RowLayout {
            Coin { size:25 }
            Label { text: qsTr("%1 credits").arg(root.dataSet.credits || 0); font.pixelSize: 23; font.bold: true; color: root.theme.accent; Layout.fillWidth: true }
            Label { text: root.dataSet.premium ? qsTr("Premium until %1").arg(Qt.formatDate(new Date(root.dataSet.until_ms),"d MMM yyyy")) : qsTr("Free plan") }
        }
        ColumnLayout {
            enabled: !root.busy && !!root.dataSet.limits
            Layout.fillWidth: true
            spacing: 8
            RowLayout {
                Field { id: amount; objectName: "creditAmount"; Layout.fillWidth: true; placeholderText: qsTr("Credits to add"); validator: IntValidator { bottom: 1; top: 1000000000 } }
                ActionButton {
                    objectName: "creditUser"
                    kind: "primary"; text: qsTr("Add credits")
                    enabled: amount.acceptableInput
                    onClicked: root.ask({op:"CREDIT",amount:Number(amount.text)},qsTr("Add %1 credits to @%2?").arg(amount.text).arg(root.person.username))
                }
            }
            RowLayout {
                Field { id: tag; Layout.fillWidth: true; maximumLength: 24; placeholderText: qsTr("Public tag · clear to remove") }
                ActionButton { text: qsTr("Save tag"); onClicked: root.apply({op:"TAG",tag:tag.text}) }
            }
            RowLayout {
                Field { id: days; Layout.fillWidth: true; placeholderText: qsTr("Days"); validator: IntValidator { bottom: 1; top: 3650 } }
                ActionButton {
                    enabled: days.acceptableInput
                    text: root.dataSet.premium ? qsTr("Extend Premium") : qsTr("Grant Premium")
                    onClicked: root.ask({op:"GRANT",days:Number(days.text)},qsTr("Add %1 days at no charge and turn off automatic renewal?").arg(days.text))
                }
                ActionButton {
                    visible: !!root.dataSet.premium; kind: "danger"; text: qsTr("Revoke")
                    onClicked: root.ask({op:"GRANT",days:0},qsTr("End Premium and automatic renewal now?"))
                }
            }
            RowLayout {
                Label { Layout.fillWidth: true; text: root.dataSet.refreshAt ? qsTr("%1 used · Refreshes %2").arg(root.theme.formatBytes(root.dataSet.networkUsed||0)).arg(Qt.formatDate(new Date(Number(root.dataSet.refreshAt)),"d MMM yyyy")) : qsTr("Usage"); font.bold: true }
                ActionButton {
                    text: qsTr("Reset usage")
                    onClicked: root.ask({op:"RESET"},qsTr("Restore the allowance for free and start a new 30-day cycle?"))
                }
            }
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: (root.dataSet.limits || []).filter(it=>it.kind!=="videos" && it.kind!=="images")
            clip: true
            delegate: RowLayout {
                required property var modelData
                width: ListView.view.width-8; height: 24
                Label { text:({chat_downloads:qsTr("Chat downloads"),files:qsTr("File uploads"),downloads:qsTr("Folder downloads"),calls:qsTr("Calls"),meetings:qsTr("Meetings"),messages:qsTr("Messages"),channels:qsTr("Channels")})[parent.modelData.kind] || parent.modelData.kind; Layout.fillWidth: true }
                Label { text: root.theme.formatBytes(parent.modelData.volume); color: root.theme.textMuted }
            }
            ScrollBar.vertical: ChatScrollBar {}
        }
        RowLayout {
            Label { Layout.fillWidth: true; text: root.busy ? qsTr("Loading…") : root.feedback; wrapMode: Text.Wrap; color: root.failed ? root.theme.danger : root.theme.success }
            ActionButton { text: qsTr("Close"); onClicked: root.close() }
        }
    }
}
