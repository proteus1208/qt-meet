import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet

AppDialog {
    id: panel
    objectName:"multiGroups"
    signal choose(var space)
    signal newChild(var id,bool channel)
    property var selected:0
    property bool editing:false
    property bool waiting:false
    property string error
    property string action
    property bool roster:false
    readonly property var groups:(Session.account.collections || []).slice().sort((a,b)=>Number(b.mine||b.following)-Number(a.mine||a.following))
    readonly property var current:groups.find(g=>g.id===selected) || ({})
    readonly property bool inside: !!current.mine || !!current.following
    title:editing ? selected?qsTr("Edit multi-group"):qsTr("New multi-group") : selected?current.title || qsTr("Multi-group"):qsTr("Multi-groups")
    parent:Overlay.overlay; anchors.centerIn:parent
    width:Math.min(550,parent.width-24); height:Math.min(editing ? 530 : 600,parent.height-32)
    focus:true
    function browse(id) { editing=false; selected=id; roster=false; open() }
    function createNew() { edit({}); open() }
    function edit(g) {
        selected=g.id||0
        name.text=g.title||""
        identity.text=g.handle||""
        invite.clear()
        locked.checked=g.hidden===undefined || g.hidden
        editing=true; error=""
        Qt.callLater(()=>name.forceActiveFocus())
    }
    function submit(op,peer=0) {
        if (Session.accountBusy || waiting) return
        error=""; waiting=true; action=op
        Session.accountAction({op:"COLLECTION",collection:{id:selected,action:op,title:name.text,handle:identity.text,
            hidden:locked.checked,invitees:invite.usernames,peer:peer}})
    }
    onAboutToShow:{ waiting=false; error=""; query.clear(); Chat.spaceAction("LIST") }
    Connections {
        target:Session
        function onAccountResult(message,failed) {
            if (!panel.waiting) return
            panel.waiting=false
            if (failed) { panel.error=message; return }
            if (panel.action==="save" && !panel.selected)
                panel.selected=panel.groups.find(g=>g.mine && g.title.toLowerCase()===name.text.trim().replace(/\s+/g," ").toLowerCase())?.id || 0
            if (panel.action==="leave" || panel.action==="delete") panel.selected=0
            panel.editing=false
            Chat.spaceAction("LIST")
        }
    }
    AppDialog {
        id:remove; parent:Overlay.overlay; anchors.centerIn:parent
        width:Math.min(parent.width-24,380); implicitHeight:214; title:qsTr("Delete this multi-group?")
        confirmLabel:qsTr("Delete"); destructive:true
        contentItem:Label { text:qsTr("Child chats will remain private and keep their members."); wrapMode:Text.Wrap }
        onAccepted:panel.submit("delete")
    }
    contentItem:ColumnLayout {
        spacing:12
        enabled:!panel.waiting
        ColumnLayout {
            visible:panel.editing; spacing:12
            Label { text:qsTr("Create and manage groups and channels under one membership."); Layout.fillWidth:true; wrapMode:Text.Wrap; color:panel.dialogTheme.textMuted }
            Field { id:name; Layout.fillWidth:true; maximumLength:80; placeholderText:qsTr("Multi-group name") }
            SpaceIdentity { id:identity; controller:Chat; title:name.text; multi:true; roomId:panel.selected }
            Toggle { id:locked; text:checked?qsTr("Private · invitation only"):qsTr("Public · anyone can find and join") }
            Label { text:qsTr("Add members"); font.weight:Font.DemiBold }
            UserSelector { id:invite; controller:Chat; exclude:panel.current.members||[]; Layout.fillWidth:true }
            Item { Layout.fillHeight:true }
        }
        ColumnLayout {
            visible:!panel.editing; spacing:10
            Field { id:query; Layout.fillWidth:true; visible:!panel.selected; glyph:"search"; placeholderText:qsTr("Find a multi-group by name or @id") }
            RowLayout {
                visible:!!panel.selected
                ActionButton { glyph:"back"; kind:"quiet"; onClicked:panel.selected=0 }
                Label {
                    Layout.fillWidth:true; elide:Text.ElideRight; textFormat:Text.PlainText
                    text:(panel.current.handle ? "@"+panel.current.handle+"  ·  ":"")+(panel.current.hidden?qsTr("Private"):qsTr("Public"))+"  ·  "+(panel.current.owner||"")
                }
                ActionButton { visible:!!panel.current.mine; text:qsTr("Manage"); glyph:"settings"; onClicked:panel.edit(panel.current) }
                ActionButton { visible:!panel.current.mine; enabled:!Session.accountBusy; kind:"primary"; text:panel.inside?qsTr("Leave"):qsTr("Join"); onClicked:panel.submit(panel.inside?"leave":"follow") }
            }
            RowLayout {
                visible:!!panel.selected && !!panel.current.mine
                ActionButton { text:panel.roster?qsTr("Chats"):qsTr("Members"); onClicked:panel.roster=!panel.roster }
                Item { Layout.fillWidth:true }
                ActionButton { visible:!!Session.account.permissions?.can_group; glyph:"plus"; text:qsTr("Group"); onClicked:{panel.close(); panel.newChild(panel.selected,false)} }
                ActionButton { visible:!!Session.account.permissions?.can_channel; glyph:"plus"; text:qsTr("Channel"); onClicked:{panel.close(); panel.newChild(panel.selected,true)} }
            }
            ListView {
                id:items; Layout.fillWidth:true; Layout.fillHeight:true; clip:true; spacing:5
                ScrollBar.vertical:ChatScrollBar {}
                model:!panel.selected ? panel.groups.filter(g=>(g.title+" @"+(g.handle||"")).toLowerCase().includes(query.text.toLowerCase())) :
                    panel.roster ? panel.current.members||[] : Chat.spaces.filter(c=>(panel.current.chats||[]).includes(c.id))
                Label {
                    anchors.centerIn:parent; visible:!items.count; color:panel.dialogTheme.textMuted
                    text:!panel.selected ? qsTr("No multi-groups found") : panel.roster ? qsTr("No other members") :
                        panel.inside ? qsTr("No groups or channels yet") : qsTr("Join to see the conversations")
                }
                delegate:ItemDelegate {
                    id:row; required property var modelData
                    width:items.width-10; height:60
                    readonly property bool person:!!panel.selected && panel.roster
                    background:Rectangle { radius:10; color:row.hovered?panel.dialogTheme.accentSoft:panel.dialogTheme.bg }
                    contentItem:RowLayout {
                        Avatar { visible:row.person; size:36; userId:row.modelData.id; name:row.modelData.display_name||"" }
                        Glyph { visible:!row.person; name:!panel.selected?"folder":row.modelData.channel?"announce":"people"; color:panel.dialogTheme.accent; size:21 }
                        ColumnLayout {
                            Label { text:row.modelData.title||row.modelData.display_name||""; font.bold:true; textFormat:Text.PlainText; elide:Text.ElideRight; Layout.fillWidth:true }
                            Label { text:row.person ? "@"+row.modelData.username : (row.modelData.handle ? "@"+row.modelData.handle+"  ·  ":"")+
                                (row.modelData.hidden ? qsTr("Private"):qsTr("Public"))+(row.modelData.mine?qsTr("  ·  Owner"):""); color:panel.dialogTheme.textMuted; font.pixelSize:12 }
                        }
                        ActionButton {
                            visible:row.person && !!panel.current.mine
                            readonly property bool pinned:(panel.current.tabs||[]).some(u=>u.id===row.modelData.id)
                            text:pinned?qsTr("Remove tab"):qsTr("Add tab"); glyph:"user"; kind:pinned?"selected":"secondary"
                            enabled:!Session.accountBusy; onClicked:panel.submit(pinned?"untab":"tab",row.modelData.id)
                            hint:qsTr("Give members a shortcut to their own private chat with this person")
                        }
                        ActionButton { visible:row.person; enabled:!Session.accountBusy; text:qsTr("Remove"); kind:"quiet"; onClicked:panel.submit("remove",row.modelData.id) }
                    }
                    onClicked:{
                        if (!panel.selected) { panel.selected=modelData.id; panel.roster=false }
                        else if (!person) {panel.close(); panel.choose(modelData)}
                    }
                }
            }
        }
        Label { visible:!!panel.error; text:panel.error; color:panel.dialogTheme.danger; Layout.fillWidth:true; wrapMode:Text.Wrap }
        RowLayout {
            ActionButton { visible:panel.editing && !!panel.selected; kind:"danger"; glyph:"trash"; onClicked:remove.open() }
            Item { Layout.fillWidth:true }
            ActionButton { text:panel.editing?qsTr("Cancel"):qsTr("Close"); kind:"quiet"; onClicked:panel.editing && panel.selected ? panel.editing=false : panel.close() }
            ActionButton { visible:panel.editing; text:panel.selected?qsTr("Save"):qsTr("Create"); kind:"primary"; enabled:identity.valid && invite.complete && !Session.accountBusy; onClicked:panel.submit("save") }
        }
    }
}
