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
    readonly property var usage: {
        // File volume already includes photo and video uploads.
        const labels={
            chat_downloads:[qsTr("Chat attachments received"),"#b497ff"],
            files:[qsTr("Chat attachments sent"),"#688ffc"],
            downloads:[qsTr("Shared folders · playback and downloads"),"#23bfcb"],
            calls:[qsTr("One-to-one calls"),"#f38aaa"],
            meetings:[qsTr("Meetings"),"#f3aa54"],
            messages:[qsTr("Text messages sent"),"#92c765"],
            channels:[qsTr("Live streams and previews"),"#3fca93"]
        }
        return (dataSet.limits||[]).filter(v=>labels[v.kind]).map(v=>({
            caption:labels[v.kind][0],ink:labels[v.kind][1],bytes:Number(v.volume)
        })).sort((a,b)=>b.bytes-a.bytes || a.caption.localeCompare(b.caption))
    }
    readonly property double total:usage.reduce((n,v)=>n+v.bytes,0)
    property bool busy: false
    property var change: ({})
    property string feedback
    property bool failed: false
    objectName: "manageWallet"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(624,parent.width-30)
    height: Math.min(662,parent.height-30)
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
            if (!uid && payload.badgeUser===root.person.id && payload.awards) {
                root.dataSet=Object.assign({},root.dataSet,{awards:payload.awards})
                return
            }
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
        id:awards; objectName:"memberBadges"; title:qsTr("Badges · %1").arg(root.person.name || root.person.username || "")
        anchors.centerIn:parent; parent:Overlay.overlay; closeOnly:true
        width:Math.min(515,parent.width-32); height:Math.min(525,parent.height-32)
        Loader {
            id:editorLoader; active:awards.visible
            sourceComponent:NoticeEditor { badgeUser:root.person.id || 0; objectName:"badgeEditor" }
        }
        contentItem:ColumnLayout {
            spacing:12
            RowLayout {
                Label { text:qsTr("Visible on this profile. Attachments are free."); wrapMode:Text.Wrap; Layout.fillWidth:true; color:root.theme.textMuted }
                ActionButton { objectName:"createBadge"; glyph:"plus"; kind:"primary"; text:qsTr("New badge"); onClicked:editorLoader.item.start(null) }
            }
            ListView {
                Layout.fillHeight:true; Layout.fillWidth:true; clip:true; spacing:6
                model:root.dataSet.awards || []
                ScrollBar.vertical:ChatScrollBar {}
                Label { anchors.centerIn:parent; visible:!parent.count; text:qsTr("No badges yet"); color:root.theme.textDim }
                delegate:Rectangle {
                    id:award; required property var modelData
                    width:ListView.view.width-14; height:76; radius:12; color:root.theme.surfaceAlt
                    readonly property var photo:modelData.attachments.find(a=>a.image)
                    RowLayout {
                        anchors.fill:parent; anchors.margins:10; spacing:12
                        Image { visible:!!award.photo; source:award.photo?Admin.noticeUrl(award.photo.asset):""; sourceSize:Qt.size(96,96); fillMode:Image.PreserveAspectFit; Layout.preferredWidth:52; Layout.preferredHeight:52 }
                        Glyph { visible:!award.photo; name:"star"; size:24; color:root.theme.accent }
                        ColumnLayout {
                            Layout.fillWidth:true
                            Label { text:award.modelData.title; textFormat:Text.PlainText; elide:Text.ElideRight; Layout.fillWidth:true; font.bold:true }
                            Label { text:award.modelData.body||qsTr("%1 attachments").arg(award.modelData.attachments.length); textFormat:Text.PlainText; color:root.theme.textMuted; elide:Text.ElideRight; Layout.fillWidth:true }
                        }
                        ActionButton { glyph:"edit"; hint:qsTr("Edit badge"); onClicked:editorLoader.item.start(award.modelData) }
                    }
                }
            }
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
                Field { id: amount; objectName: "creditAmount"; Layout.fillWidth: true; placeholderText: qsTr("Credits to add"); validator:RegularExpressionValidator { regularExpression:/[0-9]{1,10}([.][0-9]{1,2})?/ } }
                ActionButton {
                    objectName: "creditUser"; glyph:"coin"; Layout.preferredWidth:176
                    kind: "primary"; text: qsTr("Add credits")
                    enabled: amount.acceptableInput && Number(amount.text)>0 && Number(amount.text)<=1000000000
                    onClicked: root.ask({op:"CREDIT",amount:amount.text},qsTr("Add %1 credits to @%2?").arg(amount.text).arg(root.person.username))
                }
            }
            RowLayout {
                Field { id: tag; Layout.fillWidth: true; maximumLength: 24; placeholderText: qsTr("Public tag · clear to remove") }
                ActionButton { glyph:"tag"; Layout.preferredWidth:176; text: qsTr("Save tag"); onClicked: root.apply({op:"TAG",tag:tag.text}) }
            }
            RowLayout {
                Field { id: days; Layout.fillWidth: true; placeholderText: qsTr("Days"); validator: IntValidator { bottom: 1; top: 3650 } }
                ActionButton {
                    glyph:"crown"; Layout.preferredWidth:176; enabled: days.acceptableInput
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
                    glyph:"refresh"; Layout.preferredWidth:176; text: qsTr("Reset usage")
                    onClicked: root.ask({op:"RESET"},qsTr("Restore the allowance for free and start a new 30-day cycle?"))
                }
            }
        }
        Rectangle {
            Layout.fillWidth:true; implicitHeight:11; color:root.theme.surfaceAlt; radius:4
            Row {
                anchors.fill:parent
                Repeater {
                    model:root.usage
                    Rectangle {
                        required property var modelData
                        width:parent.width*modelData.bytes/Math.max(1,root.total)
                        height:parent.height; color:modelData.ink
                    }
                }
            }
        }
        ListView {
            Layout.fillWidth:true; Layout.fillHeight:true; model:root.usage; clip:true
            delegate:RowLayout {
                required property var modelData
                width:ListView.view.width-14; height:27; spacing:9
                Rectangle { implicitWidth:9; implicitHeight:9; radius:5; color:parent.modelData.ink }
                Label { text:parent.modelData.caption; Layout.fillWidth:true; elide:Text.ElideRight }
                Label { text:root.theme.formatBytes(parent.modelData.bytes); font.weight:Font.DemiBold }
                Label {
                    Layout.preferredWidth:55; horizontalAlignment:Text.AlignRight; color:root.theme.textMuted
                    text:(100*parent.modelData.bytes/Math.max(1,root.total)).toFixed(1)+"%"
                }
            }
            ScrollBar.vertical: ChatScrollBar {}
        }
        RowLayout {
            Label { Layout.fillWidth: true; text: root.busy ? qsTr("Loading…") : root.feedback; wrapMode: Text.Wrap; color: root.failed ? root.theme.danger : root.theme.success }
            Label { text:qsTr("Level %1").arg(root.dataSet.level?.number || 1); color:root.theme.accent }
            ActionButton { objectName:"openBadges"; text:qsTr("Badges (%1)").arg(root.dataSet.awards?.length || 0); enabled:!root.busy; glyph:"star"; onClicked:awards.open() }
            ActionButton { text: qsTr("Close"); onClicked: root.close() }
        }
    }
}
