import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Dialogs as Dialogs
import QtMeet.Server
import "components"

AppDialog {
    id: editor
    objectName: "noticeEditor"
    property double badgeUser:0
    property string noticeId
    property var files: []
    property string problem
    property bool saving: false
    title:badgeUser ? (noticeId ? qsTr("Edit badge") : qsTr("Award badge")) : noticeId ? qsTr("Edit notice") : qsTr("New notice")
    parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(630,parent.width-34); height: Math.min(660,parent.height-34)
    closePolicy: saving ? Popup.NoAutoClose : Popup.CloseOnEscape
    function start(entry) {
        noticeId=entry?.id || ""
        headline.text=entry?.title || ""
        content.text=entry?.body || ""
        files=entry?.attachments || []
        problem=""
        open()
        headline.forceActiveFocus()
    }
    function save(remove) {
        saving=true
        problem=""
        Admin.manageAccount(0,{op:remove?"NOTICE_DELETE":"NOTICE_SAVE",id:noticeId,badgeUser:badgeUser,
                            title:headline.text,body:content.text,attachments:files})
    }
    Connections {
        target: Admin
        function onRunningChanged() { if (!Admin.running) { editor.saving=false; editor.close() } }
        function onAccountReady(uid,result) {
            if (!editor.saving || uid || !String(result.adminCommand).startsWith("NOTICE_")) return
            editor.saving=false
            editor.problem=result.error || ""
            if (!editor.problem) editor.close()
        }
    }
    Dialogs.FileDialog {
        id: picker
        property bool picture: false
        fileMode: Dialogs.FileDialog.OpenFiles
        nameFilters: picture ? [qsTr("Pictures (*.png *.jpg *.jpeg *.webp *.bmp)")] : [qsTr("All files (*)")]
        onAccepted: {
            const next=editor.files.slice()
            for (const url of selectedFiles) {
                const name=decodeURIComponent(url.toString().split("/").pop())
                next.push({name:name,source:url.toString(),image:picture})
            }
            if (next.length>16) editor.problem=qsTr("Choose up to 16 attachments.")
            else { editor.files=next; editor.problem="" }
        }
    }
    AppDialog {
        id: confirm; title:editor.badgeUser ? qsTr("Remove this badge and its attachments?") : qsTr("Delete this notice and its attachments?")
        anchors.centerIn: parent; parent: Overlay.overlay
        width: Math.min(420,parent.width-32); confirmLabel: qsTr("Delete"); destructive:true
        onAccepted: editor.save(true)
    }
    contentItem: ColumnLayout {
        spacing: 10
        Field {
            id: headline; objectName: "noticeTitle"
            Layout.fillWidth:true; maximumLength:300
            placeholderText:editor.badgeUser ? qsTr("Badge title") : qsTr("Title shown in the client header")
        }
        ScrollView {
            Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 80
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical: ChatScrollBar {}
            TextArea {
                id: content; objectName: "noticeText"; wrapMode: TextEdit.Wrap
                textFormat: TextEdit.PlainText; placeholderText: editor.badgeUser ? qsTr("What did this member achieve?") : qsTr("Write a notice…")
                color: editor.dialogTheme.text; padding:12
                background: Rectangle { radius: 10; color: editor.dialogTheme.surfaceAlt; border.color: editor.dialogTheme.border }
            }
        }
        RowLayout {
            ActionButton { glyph:"image"; text:qsTr("Add images"); onClicked:{ picker.picture=true; picker.open() } }
            ActionButton { glyph:"folder"; text:qsTr("Attach files"); onClicked:{ picker.picture=false; picker.open() } }
            Item { Layout.fillWidth:true }
            Label { text:editor.files.length+" / 16"; color:editor.dialogTheme.textMuted }
        }
        ListView {
            id: attachments; clip: true; visible: count>0
            Layout.fillWidth:true; Layout.preferredHeight: Math.min(170,count*78)
            model:editor.files
            ScrollBar.vertical: ChatScrollBar {}
            delegate: RowLayout {
                required property var modelData
                required property int index
                width:attachments.width-20; height:modelData.image?78:42
                Image {
                    visible:!!modelData.image
                    Layout.preferredWidth:92; Layout.preferredHeight:70
                    source:visible ? modelData.source || Admin.noticeUrl(modelData.asset) : ""
                    asynchronous:true; sourceSize:Qt.size(200,150); fillMode:Image.PreserveAspectFit
                }
                Glyph { visible:!modelData.image; name:"clip"; color:editor.dialogTheme.accent; size:18 }
                Label { Layout.fillWidth:true; text:modelData.name || String(modelData.source||"").split("/").pop() || qsTr("Attachment"); textFormat:Text.PlainText; elide:Text.ElideMiddle }
                ActionButton {
                    glyph:"close"; kind:"quiet"; hint:qsTr("Remove attachment")
                    onClicked:{ const list=editor.files.slice(); list.splice(index,1); editor.files=list }
                }
            }
        }
        Label { Layout.fillWidth:true; visible:!!text; text:editor.problem; wrapMode:Text.Wrap; color:editor.dialogTheme.danger }
        RowLayout {
            ActionButton { visible:!!editor.noticeId; glyph:"trash"; kind:"danger"; enabled:!editor.saving; onClicked:confirm.open() }
            Item { Layout.fillWidth:true }
            BusyIndicator { visible:running; running:editor.saving; implicitWidth:30; implicitHeight:30 }
            ActionButton { kind:"quiet"; text:qsTr("Cancel"); enabled:!editor.saving; onClicked:editor.close() }
            ActionButton {
                objectName:"publishNotice"; kind:"primary"; glyph:"announce"
                text:editor.noticeId ? qsTr("Save changes") : editor.badgeUser ? qsTr("Award badge") : qsTr("Publish")
                enabled:!editor.saving && !!headline.text.trim() && content.length<=5000
                onClicked:editor.save(false)
            }
        }
    }
}
