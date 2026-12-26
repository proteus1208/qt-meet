import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "Emoji.js" as Emoji

AppDialog {
    id: panel
    objectName:"replyThread"
    required property var conversation
    property var rootId:0
    property var rows:[]
    property bool more:false
    property bool busy:false
    property var targetId:rootId
    property string targetName
    parent:Overlay.overlay
    anchors.centerIn:parent
    width:Math.min(510,parent.width-24); height:Math.min(620,parent.height-32)
    closePolicy:Popup.CloseOnEscape | Popup.CloseOnPressOutside
    focus:true
    function showThread(id) {
        rootId=id; rows=[]; more=false; input.clear(); targetId=id; targetName=""
        open(); fetch(0)
    }
    function fetch(before) {
        busy=true
        conversation.browseHistory(rootId,before)
    }
    function send() {
        const body=input.text.trim()
        if (!body || !conversation.canSend) return
        conversation.sendText(Emoji.expand(body,Session.account.emoji || []),targetId)
        input.clear(); targetId=rootId; targetName=""
    }
    Timer { id:refresh; interval:150; onTriggered:if(panel.visible) panel.fetch(0) }
    Connections {
        target:panel.conversation
        function onThreadChanged() { if(panel.visible) refresh.restart() }
        function onThreadReady(id,batch,hasMore,before) {
            if (!panel.visible || id!==panel.rootId) return
            panel.busy=false
            panel.more=hasMore
            const length=panel.rows.length
            if (before) {
                panel.rows=batch.concat(panel.rows)
                Qt.callLater(()=>list.positionViewAtIndex(batch.length,ListView.Contain))
            } else {
                if (length && batch.length && panel.rows[0].id<batch[0].id) {
                    panel.more=panel.rows[0].id!==id
                    panel.rows=panel.rows.filter(r=>r.id<batch[0].id).concat(batch)
                } else panel.rows=batch
                Qt.callLater(list.positionViewAtEnd)
            }
        }
    }
    contentItem:ColumnLayout {
        spacing:10
        RowLayout {
            Label { text:qsTr("Thread"); font.pixelSize:20; font.weight:Font.DemiBold; Layout.fillWidth:true }
            ActionButton { text:qsTr("Original message"); kind:"quiet"; onClicked:{panel.close();panel.conversation.visitPin(panel.rootId)} }
            ActionButton { glyph:"close"; kind:"quiet"; onClicked:panel.close() }
        }
        ListView {
            id:list; clip:true; Layout.fillWidth:true; Layout.fillHeight:true
            model:panel.rows; spacing:6
            ScrollBar.vertical:ChatScrollBar {}
            header:ActionButton { text:qsTr("Earlier replies"); visible:panel.more; height:visible?36:0; enabled:!panel.busy; onClicked:panel.fetch(panel.rows[0].id) }
            Label { anchors.centerIn:parent; visible:!list.count; text:panel.busy?qsTr("Loading…"):qsTr("Thread unavailable") }
            delegate:Rectangle {
                id:row
                required property var modelData
                width:list.width-12
                implicitHeight:body.implicitHeight+22
                radius:12
                color:modelData.id===panel.rootId?panel.dialogTheme.accentSoft:panel.dialogTheme.bg
                ColumnLayout {
                    id:body; x:12; y:10; width:parent.width-24; spacing:4
                    RowLayout {
                        Label { text:row.modelData.author; textFormat:Text.PlainText; font.weight:Font.DemiBold; color:panel.dialogTheme.accent; elide:Text.ElideRight; Layout.fillWidth:true }
                        Label { text:Qt.formatDateTime(new Date(row.modelData.sent),"d MMM  hh:mm"); font.pixelSize:12; color:panel.dialogTheme.textMuted }
                        ActionButton {
                            glyph:"reply"; kind:"quiet"; visible:panel.conversation.canSend && !row.modelData.deleted; implicitHeight:30
                            onClicked:{panel.targetId=row.modelData.id; panel.targetName=row.modelData.author; input.forceActiveFocus()}
                        }
                    }
                    Label {
                        id:replyBody
                        Layout.fillWidth:true; wrapMode:Text.Wrap; textFormat:Text.RichText
                        readonly property string raw:row.modelData.deleted ? qsTr("Message deleted") :
                            [row.modelData.body,row.modelData.attachment].filter(Boolean).join("\n")
                        readonly property var formatted:Emoji.inlineMessage(raw,Session.account.emoji,20,Screen.devicePixelRatio)
                        text:Emoji.mentionLinks(formatted?.html || Emoji.escapeText(raw),panel.dialogTheme.dark)
                        HoverHandler { enabled:!!replyBody.hoveredLink; cursorShape:Qt.PointingHandCursor }
                        onLinkActivated:link=>{
                            if (link.startsWith("mention:live-")) Call.refreshChannels(link.slice(8))
                            else if (link.startsWith("mention:")) Chat.resolveMention(link.slice(8))
                        }
                    }
                }
                TapHandler {
                    enabled:!row.modelData.deleted && !replyBody.hoveredLink
                    onTapped:{panel.close(); panel.conversation.visitPin(row.modelData.id)}
                }
            }
        }
        RowLayout {
            visible:panel.targetId!==panel.rootId
            Label { text:qsTr("Reply to %1").arg(panel.targetName); textFormat:Text.PlainText; Layout.fillWidth:true; elide:Text.ElideRight }
            ActionButton { glyph:"close"; kind:"quiet"; onClicked:panel.targetId=panel.rootId }
        }
        RowLayout {
            visible:panel.conversation.canSend && !!panel.rows.length
            Item {
                Layout.fillWidth:true
                implicitHeight:Math.min(100,Math.max(42,input.contentHeight+16))
                ScrollView {
                    anchors.fill:parent
                    ScrollBar.horizontal.policy:ScrollBar.AlwaysOff
                    ScrollBar.vertical:ChatScrollBar {}
                    DraftEditor {
                        stylist:Chat; catalog:Session.account.emoji || []
                        id:input; objectName:"threadInput"; suggestions:replySuggestions
                        placeholderText:qsTr("Reply in thread"); padding:8
                        background:Rectangle { radius:10; color:panel.dialogTheme.bg; border.color:input.activeFocus?panel.dialogTheme.accent:panel.dialogTheme.border }
                        ContextMenu.menu:EditMenu { editor:input; copyAction:text=>Shell.copyText(Emoji.portable(text)) }
                        Keys.onPressed:event=>{
                            if (Emoji.copySelection(event,input,Shell) || replySuggestions.key(event)) return
                            if ((event.key===Qt.Key_Enter || event.key===Qt.Key_Return) && !(event.modifiers&Qt.ShiftModifier) && !inputMethodComposing) {
                                event.accepted=true
                                panel.send()
                            }
                        }
                    }
                }
                Completions {
                    id:replySuggestions; objectName:"threadCompletions"
                    editor:input; catalog:Session.account.emoji || []
                    width:parent.width; y:-height-6
                }
            }
            ActionButton { text:qsTr("Send"); kind:"primary"; enabled:!!input.text.trim(); onClicked:panel.send() }
        }
    }
}
