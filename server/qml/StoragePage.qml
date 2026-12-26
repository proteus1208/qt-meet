import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import QtMeet.Server
import "theme"
import "components"

Item {
    id:page
    objectName:"storagePage"
    signal policyRequested()
    signal databaseRequested()
    property double dbSize:-1
    Timer { interval:60000; running:page.visible && Admin.running; repeat:true; triggeredOnStart:true; onTriggered:Admin.readDatabaseSize() }
    readonly property Theme theme:Theme {}
    property var stats:({})
    readonly property bool warning:(stats.folders||[]).some(v=>v.constrained || v.available<=0)
    Timer { interval:30000; running:Admin.running; repeat:true; triggeredOnStart:true; onTriggered:Admin.refreshVolumes() }
    Connections {
        target:Admin
        function onDatabaseSizeReady(bytes) { page.dbSize=bytes }
        function onVolumesReady(folders) { page.stats=Object.assign({},page.stats,{folders:folders}) }
    }
    property bool busy:false
    property bool byOwner:false
    function diskLabel(data) {
        return data.available>=0 ? qsTr("Disk %1   ·   %2 free of %3").arg(data.disk).arg(bytes(data.available)).arg(bytes(data.capacity)) : qsTr("Disk unavailable")
    }
    FolderDialog {
        id:pickFolder; title:qsTr("Choose where to store attachments")
        onAccepted:folderEditor.showFolder(selectedFolder,null)
    }
    AppDialog {
        id:folderEditor; objectName:"folderEditor"
        parent:Overlay.overlay; anchors.centerIn:parent; modal:true
        width:Math.min(460,parent.width-26); padding:22
        background:PanelSurface {}
        property url location
        property var item: null
        property var disk:({})
        function showFolder(path,existing) {
            location=path
            item=existing
            disk=existing || Admin.folderDisk(path)
            unlimited.checked=!!existing && existing.quota<0
            gb.text=existing && existing.quota>=0 ? String(existing.quota/1e9) : "100"
            open()
        }
        contentItem:ColumnLayout {
            spacing:13
            Title { text:folderEditor.item ? qsTr("Edit folder limit") : qsTr("Add attachment folder") }
            Label {
                Layout.fillWidth:true; wrapMode:Text.WrapAnywhere; textFormat:Text.PlainText
                text:folderEditor.item?.path || decodeURIComponent(String(folderEditor.location)).replace(/^file:\/\/\//,"")+"/QtMeet-blobs"
            }
            Note { Layout.fillWidth:true; text:page.diskLabel(folderEditor.disk); wrapMode:Text.Wrap }
            RowLayout {
                Label { text:qsTr("Folder limit"); Layout.fillWidth:true }
                Field {
                    id:gb; objectName:"folderQuota"; enabled:!unlimited.checked
                    Layout.preferredWidth:130; selectByMouse:true
                    validator:DoubleValidator { bottom:0; top:9000000; decimals:9; notation:DoubleValidator.StandardNotation; locale:"C" }
                }
                Label { text:qsTr("GB") }
            }
            Toggle { id:unlimited; text:qsTr("Use all available disk space") }
            RowLayout {
                readonly property double room:Math.max(0,Number(folderEditor.disk.available||0)+Number(folderEditor.item?.used||0))
                visible:!unlimited.checked && gb.acceptableInput && Number(gb.text)*1e9>room
                Glyph { name:"warning"; size:18; color:"#f6aa42" }
                Note {
                    Layout.fillWidth:true; wrapMode:Text.Wrap; color:"#f6aa42"
                    text:qsTr("The disk currently limits this folder to %1. The limit will rise as space becomes available.").arg(page.bytes(parent.room))
                }
            }
            Note {
                Layout.fillWidth:true; wrapMode:Text.Wrap
                text:qsTr("Set 0 GB to pause new uploads. Lowering a limit keeps existing files. The disk’s free space always applies.")
            }
            RowLayout {
                Layout.alignment:Qt.AlignRight
                ActionButton { kind:"quiet"; text:qsTr("Cancel"); onClicked:folderEditor.close() }
                ActionButton {
                    objectName:"applyFolderLimit"; kind:"primary"
                    text:folderEditor.item ? qsTr("Save limit") : qsTr("Add folder")
                    enabled:!page.busy && (unlimited.checked || (gb.acceptableInput && Number.isFinite(Number(gb.text))))
                    onClicked:{
                        page.result=""; page.busy=true
                        Admin.setAttachmentFolder(folderEditor.location,unlimited.checked ? -1 : Math.round(Number(gb.text)*1e9),!folderEditor.item)
                        folderEditor.close()
                    }
                }
            }
        }
    }
    property string result
    readonly property real total:Number(stats.total || 0)
    readonly property bool low:stats.capacity>0 && stats.available>=0 && stats.available<stats.capacity*0.1
    readonly property var categories:[
        {name:qsTr("Videos"),value:stats.videos||0,tint:"#448bfd"},
        {name:qsTr("Images"),value:stats.images||0,tint:"#21bdab"},
        {name:qsTr("Audio"),value:stats.audio||0,tint:"#a780ed"},
        {name:qsTr("Other"),value:stats.other||0,tint:"#efa84c"}
    ]
    function bytes(n) {
        return n>=1e12 ? +(n/1e12).toFixed(2)+" TB" : n>=1e9 ? +(n/1e9).toFixed(2)+" GB" :
               n>=1e6 ? +(n/1e6).toFixed(2)+" MB" : n>=1000 ? +(n/1000).toFixed(2)+" KB" : n+" B"
    }
    function refresh() {
        if (!visible || busy || !Admin.running) return
        busy=true
        Admin.inspectStorage(false)
    }
    onVisibleChanged: if (visible) { result=""; refresh() }
    Connections {
        target:Admin
        function onRunningChanged() {
            confirm.close(); folderEditor.close(); pickFolder.close()
            page.stats={}; page.busy=false; page.result=""
            page.refresh()
        }
        function onStorageReady(data) {
            page.busy=false
            if (data.error) { page.result=data.error; return }
            if (data.cleaned) {
                page.result=qsTr("Cleanup complete · %1 freed").arg(page.bytes(data.freed))
                page.refresh()
            } else page.stats=data
        }
    }
    RowLayout {
        id:databaseBar
        anchors.left:parent.left; anchors.right:parent.right; anchors.top:parent.top; spacing:14
        Glyph { name:"server"; size:21; color:page.theme.accent }
        Title { text:Admin.running && page.dbSize>=0 ? (Admin.databaseSettings().postgres ? "PostgreSQL" : "SQLite")+"  ·  "+page.bytes(page.dbSize) : qsTr("Database") }
        Note { Layout.fillWidth:true; elide:Text.ElideRight; text:Admin.running ? qsTr("Size updates every minute") : qsTr("Choose a database before starting the service") }
        ActionButton { objectName:"openDatabase"; glyph:"settings"; text:qsTr("Choose database"); enabled:!Admin.starting; onClicked:page.databaseRequested() }
    }
    component Box:Rectangle {
        color:page.theme.surface; radius:page.theme.radius
        border.color:page.theme.border; Layout.fillWidth:true
    }
    component Title:Label { font.pixelSize:16; font.weight:Font.DemiBold; color:page.theme.text }
    component Note:Label { color:page.theme.textMuted; font.pixelSize:13 }
    ColumnLayout {
        visible:Admin.running
        anchors.fill:parent; anchors.topMargin:databaseBar.height+10; spacing:12
        RowLayout {
            Layout.fillWidth:true
            Note {
                Layout.fillWidth:true; elide:Text.ElideRight
                text:page.busy ? qsTr("Checking storage…") : page.result || qsTr("Only attachments stored on this server are counted.")
            }
            ActionButton { text:qsTr("Refresh"); enabled:!page.busy; onClicked:{ page.result=""; page.refresh() } }
            ActionButton { objectName:"openStoragePolicy"; text:qsTr("Storage limits"); glyph:"settings"; onClicked:page.policyRequested() }
        }
        RowLayout {
            Layout.fillWidth:true; spacing:12
            Box {
                Layout.preferredWidth:5; implicitHeight:198
                ColumnLayout {
                    anchors.fill:parent; anchors.margins:16; spacing:10
                    RowLayout {
                        Title { text:qsTr("Attachments"); Layout.fillWidth:true }
                        Label { text:page.bytes(page.total); font.pixelSize:19; font.bold:true; color:page.theme.accent }
                    }
                    Rectangle {
                        id:track
                        Layout.fillWidth:true; implicitHeight:10; color:page.theme.surfaceAlt; radius:5
                        Row {
                            anchors.fill:parent
                            Repeater {
                                model:page.categories
                                Rectangle {
                                    required property var modelData
                                    height:track.height; width:track.width*modelData.value/Math.max(1,page.total)
                                    color:modelData.tint
                                }
                            }
                        }
                    }
                    GridLayout {
                        Layout.fillWidth:true; columns:2; rowSpacing:8; columnSpacing:14
                        Repeater {
                            model:page.categories
                            RowLayout {
                                id:category
                                required property var modelData
                                Layout.fillWidth:true; spacing:7
                                Rectangle { implicitWidth:9; implicitHeight:9; radius:5; color:category.modelData.tint }
                                Note { text:category.modelData.name; Layout.fillWidth:true }
                                Label { text:page.bytes(category.modelData.value); font.pixelSize:13 }
                            }
                        }
                    }
                    Rectangle { Layout.fillWidth:true; implicitHeight:1; color:page.theme.border }
                    Note {
                        Layout.fillWidth:true
                        text:page.stats.available>=0 ? (page.low ? qsTr("Low disk space · ") : "")+qsTr("%1 free on the default disk").arg(page.bytes(page.stats.available)) : qsTr("Disk space unavailable")
                        color:page.low ? page.theme.danger : page.theme.textMuted
                    }
                }
            }
            Box {
                Layout.preferredWidth:4; implicitHeight:198
                ColumnLayout {
                    anchors.fill:parent; anchors.margins:16; spacing:7
                    RowLayout {
                        Title { text:qsTr("Cleanup"); Layout.fillWidth:true }
                        Note { text:page.stats.automatic ? qsTr("Automatic") : qsTr("Manual"); color:page.stats.automatic ? page.theme.success : page.theme.textMuted }
                    }
                    Label { text:qsTr("%1 recoverable").arg(page.bytes(page.stats.recoverable||0)); font.pixelSize:19; font.weight:Font.DemiBold }
                    Note {
                        Layout.fillWidth:true; wrapMode:Text.Wrap
                        text:qsTr("Meeting chat clears on last exit · Unused uploads after %1 hours").arg(page.stats.graceHours||0)
                    }
                    ActionButton {
                        Layout.fillWidth:true; objectName:"previewCleanup"
                        text:qsTr("Review cleanup"); enabled:!page.busy
                        onClicked:confirm.open()
                    }
                }
            }
        }
        RowLayout {
            spacing:8
            ActionButton { glyph:"folder"; text:qsTr("Folders"); kind:page.byOwner ? "quiet":"selected"; onClicked:page.byOwner=false }
            ActionButton { glyph:"people"; text:qsTr("By owner"); kind:page.byOwner ? "selected":"quiet"; onClicked:page.byOwner=true }
            Item { Layout.fillWidth:true }
            ActionButton {
                visible:!page.byOwner; enabled:!page.busy; glyph:"plus"; kind:"primary"; text:qsTr("Add folder")
                onClicked:pickFolder.open()
            }
            Field { visible:page.byOwner; id:search; placeholderText:qsTr("Search accounts"); Layout.preferredWidth:190 }
        }
        Note {
            Layout.fillWidth:true; wrapMode:Text.Wrap
            text:page.byOwner ? qsTr("Duplicates count once per owner.") : qsTr("New uploads use the first folder with room, starting with the most recently added. Each file stays on one disk.")
        }
        Box {
            visible:!page.byOwner
            Layout.fillHeight:true
            ListView {
                id:folders; objectName:"attachmentFolders"; anchors.fill:parent; anchors.margins:8; clip:true
                model:page.stats.folders || []; spacing:6
                ScrollBar.vertical:ChatScrollBar {}
                delegate:Rectangle {
                    id:volume
                    required property var modelData
                    width:folders.width-10; height:104; radius:11; color:page.theme.surfaceAlt
                    readonly property real cap:modelData.effective
                    readonly property bool full:modelData.available<=0 || cap<=modelData.used
                    RowLayout {
                        anchors.fill:parent; anchors.margins:14; spacing:15
                        Glyph { name:volume.modelData.constrained?"warning":"storage"; color:volume.modelData.constrained ? "#f6aa42" : volume.full ? page.theme.danger : page.theme.accent; size:25 }
                        ColumnLayout {
                            Layout.fillWidth:true; spacing:8
                            RowLayout {
                                Label {
                                    Layout.fillWidth:true; Layout.minimumWidth:30; elide:Text.ElideMiddle; textFormat:Text.PlainText
                                    font.weight:Font.DemiBold
                                    text:(volume.modelData.defaultFolder ? qsTr("Default · ") : "")+volume.modelData.path
                                    ToolTip.text:volume.modelData.path; ToolTip.visible:folderHover.hovered
                                    HoverHandler { id:folderHover }
                                }
                                Label {
                                    font.weight:Font.DemiBold; color:volume.full ? page.theme.danger : page.theme.text
                                    text:page.bytes(volume.modelData.used)+" / "+(volume.modelData.quota===0 ? qsTr("Paused") : page.bytes(volume.cap))
                                }
                            }
                            Rectangle {
                                Layout.fillWidth:true; implicitHeight:6; radius:3; color:page.theme.border
                                Rectangle {
                                    height:parent.height; radius:3; width:parent.width*Math.min(1,volume.modelData.used/Math.max(1,volume.cap))
                                    color:volume.full ? page.theme.danger : page.theme.accent
                                }
                            }
                            Note { Layout.fillWidth:true; elide:Text.ElideRight; text:(volume.modelData.constrained ? qsTr("Disk limit applied · Requested %1 · ").arg(volume.modelData.quota<0?qsTr("unlimited"):page.bytes(volume.modelData.quota)) : "")+page.diskLabel(volume.modelData) }
                        }
                        ActionButton {
                            text:qsTr("Edit limit"); glyph:"edit"; enabled:!page.busy
                            onClicked:folderEditor.showFolder(volume.modelData.url,volume.modelData)
                        }
                    }
                }
            }
        }
        Box {
            visible:page.byOwner
            Layout.fillHeight:true
            ListView {
                id:owners
                anchors.fill:parent; anchors.margins:6; clip:true
                model:(page.stats.users||[]).filter(u=>(u.name+" "+u.username).toLowerCase().includes(search.text.trim().toLowerCase()))
                reuseItems:true
                ScrollBar.vertical:ChatScrollBar {}
                delegate:Item {
                    id:row
                    required property var modelData
                    readonly property real ratio:modelData.cap ? modelData.used/modelData.cap : 0
                    width:owners.width-12; height:58
                    RowLayout {
                        anchors.fill:parent; anchors.leftMargin:10; anchors.rightMargin:8; spacing:12
                        Avatar { name:row.modelData.name; size:36; seed:row.modelData.username.length*17 }
                        ColumnLayout {
                            Layout.fillWidth:true; Layout.minimumWidth:0; spacing:1
                            Label { Layout.fillWidth:true; text:row.modelData.name; elide:Text.ElideRight; textFormat:Text.PlainText; font.weight:Font.DemiBold }
                            Note { Layout.fillWidth:true; text:row.modelData.cap ? "@"+row.modelData.username : qsTr("Admin messages"); elide:Text.ElideRight; textFormat:Text.PlainText }
                        }
                        Note { text:row.modelData.premium ? qsTr("Premium") : row.modelData.cap ? qsTr("Standard") : qsTr("Server"); color:row.modelData.premium ? page.theme.accent : page.theme.textMuted }
                        Rectangle {
                            Layout.preferredWidth:Math.min(210,row.width*0.2); implicitHeight:6; radius:3; color:page.theme.surfaceAlt
                            Rectangle {
                                width:parent.width*Math.min(1,row.ratio); height:parent.height; radius:3
                                color:row.ratio>=0.9 ? page.theme.danger : page.theme.accent
                            }
                        }
                        Label {
                            Layout.preferredWidth:156; horizontalAlignment:Text.AlignRight
                            text:page.bytes(row.modelData.used)+(row.modelData.cap ? " / "+page.bytes(row.modelData.cap) : "")
                        }
                    }
                }
                Note { anchors.centerIn:parent; visible:!owners.count && !page.busy; text:qsTr("No matching accounts") }
            }
        }
    }
    AppDialog {
        id:confirm
        objectName:"cleanupDialog"
        parent:Overlay.overlay; anchors.centerIn:parent; width:Math.min(465,parent.width-24)
        modal:true; padding:22
        background:PanelSurface {}
        contentItem:ColumnLayout {
            spacing:14
            Title { text:qsTr("Review cleanup") }
            Label {
                Layout.fillWidth:true; wrapMode:Text.Wrap
                text:qsTr("Estimated space to free · %1\nMeeting attachments to replace · %2\nAbandoned transfers · %3")
                    .arg(page.bytes(page.stats.recoverable||0)).arg(page.stats.messages||0).arg(page.stats.partials||0)
            }
            Note {
                Layout.fillWidth:true; wrapMode:Text.Wrap
                text:qsTr("The server rechecks eligibility before removal. Captions and dates stay in chat. Shared copies stay available. Removed files cannot be restored here.")
            }
            RowLayout {
                Layout.alignment:Qt.AlignRight
                ActionButton { text:qsTr("Cancel"); kind:"quiet"; onClicked:confirm.close() }
                ActionButton {
                    text:qsTr("Clean up"); kind:"danger"; enabled:!page.busy && (page.stats.records>0 || page.stats.recoverable>0 || page.stats.partials>0)
                    onClicked:{ confirm.close(); page.busy=true; Admin.inspectStorage(true) }
                }
            }
        }
    }
}
