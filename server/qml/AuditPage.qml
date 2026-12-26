import QtQuick
import QtQuick.Controls
import QtMultimedia
import QtQuick.Layouts
import QtMeet.Server
import "theme"
import "components"
import "components/Emoji.js" as Emoji

Item {
    id: page
    objectName:"auditPage"
    readonly property Theme theme: Theme {}
    property var catalog: []
    readonly property var people: {
        const map={}
        for (const person of Admin.onlineUsers) map[person.id]=person
        return map
    }
    function person(id,fallback) {
        return people[id] || {id:Number(id)||0,name:fallback||qsTr("Member")}
    }
    property int category:4
    property double fromMs:0
    property double untilMs:0
    function inRange(t) { return (!fromMs || t>=fromMs) && (!untilMs || t<untilMs) }
    property var recordings:[]
    property string focusRecording
    readonly property var allRows: {
        if (category!==4 || !recordings.length) return results
        const term=keyword.text.trim().toLowerCase().replace(/^#/,"")
        const cutoff=next && results.length ? Number(results[results.length-1].sent) : Infinity
        const voices=recordings.filter(r=>inRange(Number(r.date)) && Number(r.date)<=cutoff &&
              (!term || (r.user+" "+r.kind+" "+r.room).toLowerCase().includes(term)))
          .map(r=>({record:r,author:page.person(r.user,qsTr("User #%1").arg(r.user)).name,authorId:r.user,sent:r.date,
                    body:(r.kind==="calls"?qsTr("Call audio"):qsTr("Meeting audio"))+"   ·   #"+r.room}))
        return results.concat(voices).sort((a,b)=>Number(a.sent)-Number(b.sent))
    }
    function stopAudio() { player.stop(); player.source="" }
    onCategoryChanged: { stopAudio(); if (category===4) chatId=0; refresh(false) }
    property var rooms: []
    property var lookup: ({})
    property var results: []
    readonly property string primaryAuthor: chatId && selected.kind==="personal" && results.length ? results[0].username : ""
    property var chatId: 0
    property var next: 0
    property bool busy: false
    property bool appending: false
    property string error
    readonly property var selected: lookup[String(chatId)] || ({})
    function refresh(more) {
        delay.stop()
        if (!visible || !Admin.running) return
        busy = true
        error = ""
        if (category===3) { Admin.requestAudioAudit(); return }
        if (category===4 && !more) Admin.requestAudioAudit()
        appending = !!more
        if (!more) { next = 0; results = [] }
        Admin.searchAudit(chatId,keyword.text.trim(),false,more ? next : 0,category,fromMs,untilMs,removed.checked)
    }
    function selectRoom(id) {
        chatId = id
        refresh(false)
    }
    function reset() {
        delay.stop()
        stopAudio()
        recordings=[]
        rooms = []
        lookup = ({})
        results = []
        next = 0
        busy = false
        chatId = 0
        details.close()
        details.entry = ({})
    }
    function kind(r) {
        return ({personal:qsTr("Personal"),group:qsTr("Group"),channel:qsTr("Channel"),meeting:qsTr("Meeting")})[r.kind] || qsTr("Chat")
    }
    function title(id) {
        const room = lookup[String(id)] || ({})
        return (room.title || kind(room)) + "  ·  #" + id
    }
    function status(entry) {
        if (entry.deleted) return entry.deletedAt ? qsTr("Deleted") : qsTr("Deleted · text unavailable")
        if (entry.cleared > 1) return qsTr("Cleared for both")
        if (entry.cleared) return qsTr("Cleared for one")
        return ""
    }
    function message(entry) {
        return [entry.body,entry.attachment ? qsTr("Attachment · %1").arg(entry.attachment) : ""].filter(s => !!s).join("\n")
            || qsTr("Original content unavailable")
    }
    Timer { id: delay; interval: 280; onTriggered: page.refresh(false) }
    onVisibleChanged: {
        if (visible) Qt.callLater(refresh,false)
        else reset()
    }
    Connections {
        target: Admin
        function onRunningChanged() {
            page.reset()
            if (Admin.running && page.visible) page.refresh(false)
        }
        function onAudioAuditReady(rows) {
            if (!page.visible || !Admin.running || (page.category!==3 && page.category!==4)) return
            page.recordings=rows
            if (page.category===3) {
                page.busy=false
                const at=rows.findIndex(r=>String(r.url)===page.focusRecording)
                if (at>=0) Qt.callLater(()=>recordList.positionViewAtIndex(at,ListView.Center))
                page.focusRecording=""
            }
        }
        function onAuditReady(data) {
            if (page.category===3) return
            if (!page.visible || !Admin.running || delay.running) return
            page.busy = false
            page.error = data.error || ""
            if (data.rooms) {
                const map = {}
                for (const room of data.rooms) map[String(room.id)] = room
                page.lookup = map
                page.rooms = data.rooms
            }
            const y = entries.contentY
            page.results = page.appending ? page.results.concat(data.results || []) : data.results || []
            page.next = data.next || 0
            if (page.appending) Qt.callLater(() => entries.contentY = y)
            else Qt.callLater(entries.positionViewAtBeginning)
        }
    }
    Label {
        visible: !Admin.running
        anchors.centerIn: parent
        text: qsTr("Start the server to review chat history.")
        color: page.theme.textMuted
    }
    RowLayout {
        visible:Admin.running
        width:parent.width; spacing:4
        Repeater {
            model:[qsTr("All"),qsTr("Chat"),qsTr("Media & files"),qsTr("Meetings & calls")]
            ActionButton {
                required property int index
                required property string modelData
                objectName:"auditTab"+index
                readonly property int sectionId:[4,0,5,3][index]
                kind:page.category===sectionId?"selected":"quiet"
                text:modelData
                onClicked:page.category=sectionId
            }
        }
        Item { Layout.fillWidth:true }
        ActionButton {
            objectName:"auditDates"
            glyph:"clock"; kind:page.fromMs?"selected":"normal"
            text:!page.fromMs ? qsTr("All dates") : Qt.formatDate(new Date(page.fromMs),"dd MMM yy")+" – "+Qt.formatDate(new Date(page.untilMs-1),"dd MMM yy")
            onClicked:dates.open()
        }
    }
    AppDialog {
        id:dates; parent:Overlay.overlay; anchors.centerIn:parent; width:410; modal:true
        title:qsTr("Filter by date"); padding:20; background:PanelSurface {}
        function day(t) { return Qt.formatDate(new Date(t),"yyyy-MM-dd") }
        function parse(s) {
            if(!/^\d{4}-\d\d-\d\d$/.test(s)) return 0
            const d=new Date(s+"T00:00:00")
            return !isNaN(d.getTime()) && day(d)===s ? d.getTime() : 0
        }
        function preset(days) {
            const today=new Date()
            through.text=day(today)
            today.setDate(today.getDate()+1-days)
            since.text=day(today)
        }
        onOpened:{
            if (!page.fromMs) preset(7)
            else { since.text=day(page.fromMs); through.text=day(page.untilMs-1) }
        }
        contentItem:ColumnLayout {
            spacing:12
            RowLayout {
                Repeater {
                    model:[1,7,30]
                    ActionButton { required property int modelData; text:modelData===1?qsTr("Today"):qsTr("Last %1 days").arg(modelData); onClicked:dates.preset(modelData) }
                }
            }
            GridLayout {
                columns:2
                Label { text:qsTr("From") }
                Label { text:qsTr("Through") }
                Field { id:since; Layout.fillWidth:true; placeholderText:"YYYY-MM-DD"; maximumLength:10 }
                Field { id:through; Layout.fillWidth:true; placeholderText:"YYYY-MM-DD"; maximumLength:10 }
            }
            Label { text:qsTr("Use YYYY-MM-DD. Both dates are included."); color:page.theme.textMuted }
            RowLayout {
                ActionButton { text:qsTr("All dates"); kind:"quiet"; onClicked:{ page.fromMs=page.untilMs=0; dates.close(); page.refresh(false) } }
                Item { Layout.fillWidth:true }
                ActionButton { text:qsTr("Cancel"); kind:"quiet"; onClicked:dates.close() }
                ActionButton {
                    text:qsTr("Apply"); kind:"primary"
                    enabled:dates.parse(since.text)>0 && dates.parse(through.text)>=dates.parse(since.text)
                    onClicked:{
                        page.fromMs=dates.parse(since.text)
                        const end=new Date(dates.parse(through.text))
                        end.setDate(end.getDate()+1)
                        page.untilMs=end.getTime()
                        dates.close()
                        page.refresh(false)
                    }
                }
            }
        }
    }
    MediaPlayer {
        id:player
        audioOutput:AudioOutput {}
    }
    ColumnLayout {
        anchors.fill:parent; anchors.topMargin:54; spacing:12
        visible:Admin.running && page.category===3
        RowLayout {
            Field { id:recordSearch; placeholderText:qsTr("Search user ID, session ID or type"); Layout.fillWidth:true }
            ActionButton { text:qsTr("Refresh"); glyph:"refresh"; enabled:!page.busy; onClicked:page.refresh(false) }
        }
        Label {
            text:qsTr("One track per speaker · Available after the session or every 30 minutes · Kept for 30 days")
            color:page.theme.textMuted; Layout.fillWidth:true; wrapMode:Text.Wrap
        }
        ListView {
            id:recordList
            Layout.fillHeight:true; Layout.fillWidth:true; spacing:6; clip:true
            ScrollBar.vertical:ChatScrollBar {}
            model:{
                const query=recordSearch.text.trim().toLowerCase().replace(/^#/,"")
                return page.recordings.filter(r=>page.inRange(Number(r.date)) && (!query || (r.user+" "+r.kind+" "+r.room).toLowerCase().includes(query)))
            }
            delegate:Rectangle {
                id:track
                required property var modelData
                width:recordList.width-14; height:72; radius:page.theme.radius
                readonly property bool current:String(player.source)===String(modelData.url)
                readonly property bool playing:current && player.playbackState===MediaPlayer.PlayingState
                color:current?page.theme.accentSoft:page.theme.surface
                RowLayout {
                    anchors.fill:parent; anchors.margins:12; spacing:14
                    UserAvatar { size:38; person:page.person(track.modelData.user,"") }
                    ActionButton {
                        text:track.playing?qsTr("Pause"):qsTr("Play"); kind:"selected"
                        onClicked:{
                            if (!track.current) player.source=track.modelData.url
                            if (track.playing) player.pause()
                            else player.play()
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth:true
                        Label {
                            text:(track.modelData.kind==="calls"?qsTr("Call"):qsTr("Meeting"))+" · "+page.person(track.modelData.user,qsTr("User #%1").arg(track.modelData.user)).name
                            font.weight:Font.DemiBold
                        }
                        Label { text:"#"+track.modelData.room+" · "+Math.ceil(track.modelData.bytes/1024)+" KB"; color:page.theme.textMuted; font.pixelSize:12 }
                    }
                    Label { text:Qt.formatDateTime(new Date(Number(track.modelData.date)),"dd MMM yyyy  hh:mm:ss"); color:page.theme.textMuted }
                }
            }
            Label {
                anchors.centerIn:parent
                visible:!recordList.count
                text:page.busy?qsTr("Loading audio…"):qsTr("No recordings found")
                color:page.theme.textMuted
            }
        }
        RowLayout {
            visible:!!String(player.source)
            function time(ms) { const s=Math.floor(ms/1000);return Math.floor(s/60)+":"+String(s%60).padStart(2,"0") }
            id:controls
            Label { text:controls.time(player.position) }
            ValueSlider {
                Layout.fillWidth:true; from:0; to:Math.max(1,player.duration); value:player.position
                enabled:player.seekable; onMoved:player.position=value
            }
            Label { text:controls.time(player.duration) }
            ActionButton { text:qsTr("Stop"); kind:"quiet"; onClicked:page.stopAudio() }
        }
        Label { visible:!!text; text:player.errorString; color:page.theme.danger }
    }
    RowLayout {
        anchors.fill: parent
        anchors.topMargin:54
        visible: Admin.running && page.category!==3
        spacing: 16
        Rectangle {
            Layout.fillHeight: true
            visible:page.category!==4
            Layout.preferredWidth: Math.max(236,Math.min(page.width*0.32,340))
            radius: page.theme.radius
            color: page.theme.surface
            border.color: page.theme.border
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8
                Field {
                    id: roomSearch
                    Layout.fillWidth: true
                    placeholderText: qsTr("Chat name or #ID")
                    glyph: "search"
                    maximumLength: 128
                }
                ActionButton {
                    Layout.fillWidth: true
                    alignLeft: true
                    glyph: "people"
                    kind: !page.chatId ? "selected" : "quiet"
                    text: qsTr("All conversations")
                    onClicked: page.selectRoom(0)
                }
                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    reuseItems: true
                    spacing: 3
                    Layout.rightMargin:-10
                    ScrollBar.vertical: ChatScrollBar {}
                    model: {
                        const query=roomSearch.text.trim().toLowerCase()
                        return page.rooms.filter(r => !query || String(r.id)===query.replace(/^#/,"")
                            || r.title.toLowerCase().includes(query) || page.kind(r).toLowerCase().includes(query))
                    }
                    delegate: ItemDelegate {
                        required property var modelData
                        id: room
                        width: ListView.view.width-10
                        height: 62
                        background: Rectangle {
                            radius: page.theme.radiusSm
                            color: room.modelData.id===page.chatId ? page.theme.accentSoft : room.hovered ? page.theme.surfaceHover : "transparent"
                        }
                        contentItem: RowLayout {
                            spacing: 8
                            UserAvatar { size:34; person:page.person(room.modelData.peer,room.modelData.title || page.kind(room.modelData)) }
                            ColumnLayout {
                                Layout.fillWidth:true
                                spacing: 4
                                RowLayout {
                                    Layout.fillWidth:true
                                    Label {
                                        Layout.fillWidth:true
                                        textFormat: Text.PlainText
                                        text: room.modelData.title || page.kind(room.modelData)
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }
                                    Label {
                                        font.pixelSize:11
                                        color:page.theme.textDim
                                        text: {
                                            const d=new Date(Number(room.modelData.updated))
                                            return d.toDateString()===new Date().toDateString() ? Qt.formatTime(d,"hh:mm") : Qt.formatDate(d,"d MMM")
                                        }
                                    }
                                }
                                Label {
                                    Layout.fillWidth:true
                                    elide: Text.ElideRight
                                    text: page.kind(room.modelData) + "  ·  #" + room.modelData.id + (room.modelData.removed ? qsTr("  ·  Deleted") : "")
                                    color: room.modelData.removed ? page.theme.danger : page.theme.textMuted
                                    font.pixelSize: 12
                                }
                            }
                        }
                        onClicked: page.selectRoom(modelData.id)
                    }
                }
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12
            RowLayout {
                Label {
                    text: page.chatId ? page.title(page.chatId) : qsTr("All conversations")
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                ActionButton { kind: "quiet"; text: qsTr("Refresh"); onClicked: page.refresh(false) }
            }
            Field {
                id: keyword
                objectName: "auditSearch"
                Layout.fillWidth: true
                placeholderText: qsTr("Search messages, authors and attachment names")
                maximumLength: 128
                glyph: "search"
                onTextChanged: delay.restart()
                onAccepted: page.refresh(false)
            }
            RowLayout {
                Toggle { id: removed; text: qsTr("Hide deleted"); onToggled: page.refresh(false) }
                Item { Layout.fillWidth: true }
                Label { text: qsTr("%1 shown").arg(page.allRows.length); color: page.theme.textMuted }
            }
            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true
                color: page.theme.chatBg; radius:page.theme.radius
                Image { anchors.fill: parent; fillMode: Image.Tile; visible:page.category===0; source: "theme/ChatPattern.svg"; opacity: page.theme.dark ? 0.12 : 0.2 }
                ListView {
                    id: entries
                    MiddleScroll { view:entries }
                    objectName: "auditEntries"
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    model: page.allRows
                    clip: true
                    spacing: 2
                    reuseItems: true
                    ScrollBar.vertical: ChatScrollBar {}
                    boundsBehavior: Flickable.StopAtBounds
                    topMargin: 12
                    bottomMargin: 12
                    delegate: page.category===4 || page.category===5 ? auditRow : bubble
                    Component {
                        id:auditRow
                        Rectangle {
                            required property var modelData
                            width:Math.max(0,entries.width-16); height:70
                            radius:page.theme.radius; color: hover.hovered ? page.theme.accentSoft : page.theme.surface
                            HoverHandler { id:hover; cursorShape:Qt.PointingHandCursor }
                            TapHandler {
                                onTapped: {
                                    if (!modelData.record) { details.entry=modelData; details.open(); return }
                                    recordSearch.clear()
                                    page.focusRecording=String(modelData.record.url)
                                    page.category=3
                                    player.source=modelData.record.url
                                }
                            }
                            RowLayout {
                                anchors.fill:parent; anchors.margins:10; spacing:12
                                UserAvatar { person:page.person(modelData.authorId,modelData.author); size:40 }
                                ColumnLayout {
                                    Layout.fillWidth:true; spacing:4
                                    Label { Layout.fillWidth:true; elide:Text.ElideRight; textFormat:Text.PlainText; font.weight:Font.DemiBold
                                        text:modelData.author+"   ·   "+(modelData.record?qsTr("Audio recording"):page.title(modelData.chat)) }
                                    Label { Layout.fillWidth:true; elide:Text.ElideRight; textFormat:Text.PlainText
                                        color:page.theme.textMuted; text:page.message(modelData).replace(/\s+/g," ") }
                                }
                                ColumnLayout {
                                    Label { Layout.alignment:Qt.AlignRight; color:page.theme.textMuted; text:Qt.formatDateTime(new Date(Number(modelData.sent)),"d MMM yyyy  hh:mm") }
                                    Label { Layout.alignment:Qt.AlignRight; color:"#f0717b"; text:page.status(modelData); visible:!!text }
                                }
                            }
                        }
                    }
                    property Component bubble: Component { Item {
                        id: entry
                        required property var modelData
                        required property int index
                        width: entries.width-16
                        readonly property date sent: new Date(Number(modelData.sent))
                        readonly property var previous: index>0 ? page.results[index-1] : null
                        readonly property bool day: !previous || new Date(Number(previous.sent)).toDateString()!==sent.toDateString()
                        readonly property var following:page.results[index+1]
                        function grouped(m) {
                            return !!m && m.authorId===modelData.authorId && m.chat===modelData.chat &&
                                Math.abs(Number(m.sent)-Number(modelData.sent))<300000 &&
                                new Date(Number(m.sent)).toDateString()===sent.toDateString()
                        }
                        readonly property bool first:!grouped(previous)
                        readonly property bool last:!grouped(following)
                        height: bubble.height+(day ? 41 : first ? 6 : 0)
                        Label {
                            visible: entry.day
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: Qt.formatDate(entry.sent, "MMMM d, yyyy")
                            color: page.theme.text; font.weight: Font.DemiBold; font.pixelSize: 12
                            leftPadding: 13; rightPadding: 13; topPadding: 5; bottomPadding: 5
                            background: Rectangle { color: page.theme.surfaceHover; radius: 15 }
                        }
                        readonly property string emojiImage:!modelData.attachment ? Emoji.source((modelData.body||"").trim(),page.catalog) : ""
                        readonly property bool outgoing: modelData.username===page.primaryAuthor
                        UserAvatar {
                            id: face; visible:entry.last
                            size: 34
                            person:page.person(entry.modelData.authorId,entry.modelData.author)
                            anchors.bottom: parent.bottom
                            x: entry.outgoing ? parent.width-width : 0
                        }
                        // Measure unwrapped text independently of the bubble. Its children
                        // wrap and elide to the chosen width and cannot size their parent.
                        TextMetrics { id: nameMeasure; font.pixelSize:13; font.weight:Font.DemiBold; text: entry.first ? author.text : "" }
                        TextMetrics { id: textMeasure; font.pixelSize:15; text: entry.emojiImage ? "" : body.raw }
                        TextMetrics { id:timeWidth; font.pixelSize:11; text: Qt.formatTime(entry.sent,"h:mm AP") }
                        readonly property real stampWidth: timeWidth.advanceWidth+(page.status(entry.modelData)?20:0)
                        Rectangle {
                            id: bubble
                            anchors.bottom: parent.bottom
                            x: entry.outgoing ? parent.width-width-42 : 42
                            width: Math.max(0, Math.min(entry.width*0.77, entry.width-56,
                                    Math.max(String(entry.modelData.photo || "") ? 300 : 56,
                                             entry.emojiImage ? Math.max(100,entry.stampWidth+24)
                                                              : Math.ceil(textMeasure.advanceWidth)+entry.stampWidth+34,
                                             Math.ceil(nameMeasure.advanceWidth)+24)))
                            height: content.implicitHeight+14
                            radius: 15
                            bottomLeftRadius: entry.outgoing ? radius : entry.last ? 2 : 6
                            bottomRightRadius: entry.outgoing ? (entry.last ? 2 : 6) : radius
                            topLeftRadius:entry.outgoing || entry.first ? radius : 6
                            topRightRadius:!entry.outgoing || entry.first ? radius : 6
                            MessageTail { visible:entry.last && !entry.emojiImage; outgoing:entry.outgoing; fill:bubble.color }
                            color: entry.emojiImage ? "transparent" : hover.hovered ? page.theme.surfaceHover : entry.outgoing ? page.theme.bubbleOut : page.theme.bubbleIn
                            Row {
                                id:stamp; anchors.right:parent.right; anchors.rightMargin:10; anchors.bottom:parent.bottom; anchors.bottomMargin:6
                                spacing:5
                                Glyph {
                                    visible:!!page.status(entry.modelData); name:"trash"; size:15; color:page.theme.danger
                                    ToolTip.visible:trashHover.hovered; ToolTip.text:page.status(entry.modelData)
                                    HoverHandler {id:trashHover}
                                }
                                Label { text:Qt.formatTime(entry.sent,"h:mm AP"); font.pixelSize:11; color:page.theme.textMuted }
                            }
                            HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: { details.entry=entry.modelData; details.open() } }
                            Column {
                                id: content
                                x: 11; y: 7; width: parent.width-22
                                spacing: 4
                                Label {
                                    id: author; visible:entry.first
                                    width: parent.width
                                    text: entry.modelData.author + (page.chatId ? "" : "   ·   " + page.title(entry.modelData.chat))
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    font.weight: Font.DemiBold
                                    color: page.theme.accent
                                    font.pixelSize: 13
                                }
                                Image {
                                    width: parent.width
                                    visible: !!source.toString()
                                    height: visible ? Math.min(220,width*0.7) : 0
                                    source: entry.modelData.photo || ""
                                    asynchronous: true; autoTransform: true
                                    sourceSize.width: 520; fillMode: Image.PreserveAspectFit
                                }
                                Image {
                                    anchors.horizontalCenter:parent.horizontalCenter
                                    width:68; height:68; smooth:true; mipmap:true
                                    source:entry.emojiImage; visible:!!entry.emojiImage
                                }
                                Label {
                                    id: body; visible:!entry.emojiImage
                                    width: parent.width
                                    readonly property string raw: page.message(entry.modelData)
                                    readonly property var rendered: visible ? Emoji.inlineMessage(raw,page.catalog,20) : null
                                    text: rendered?.html || Emoji.escapeText(raw)
                                    textFormat: Text.StyledText
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 15
                                }
                                Item { width:1; height:entry.emojiImage || body.contentWidth+stamp.width+10>body.width ? stamp.height : 0 }
                            }
                        }
                    }
                    }
                    onContentYChanged: if (!fetchNext.running) fetchNext.start()
                    Timer {
                        id: fetchNext
                        interval: 24
                        onTriggered: {
                            if (!entries.visible || page.busy || !page.next || delay.running || page.error) return
                            const remaining=entries.contentHeight-(entries.contentY-entries.originY)-entries.height
                            if (remaining < entries.height*1.5) page.refresh(true)
                        }
                    }
                    Label {
                        anchors.centerIn: parent
                        visible: !entries.count || !!page.error
                        text: page.error || (page.busy ? qsTr("Searching…") : qsTr("No messages found"))
                        color: page.theme.textMuted
                    }
                }
            }
        }
    }
    AppDialog {
        id: details
        property var entry: ({})
        modal: true
        anchors.centerIn: Overlay.overlay
        width: Math.min(620,page.width-30)
        height: Math.min(460,page.height)
        padding: 20
        title: qsTr("Message details")
        background: PanelSurface {}
        contentItem: ColumnLayout {
            spacing: 10
            Label { Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.Wrap; text: page.title(details.entry.chat || 0) }
            Label {
                text: (details.entry.author || "") + "  ·  @" + (details.entry.username || "") + "  ·  #" + (details.entry.id || "")
                textFormat: Text.PlainText
                Layout.fillWidth: true
                elide: Text.ElideRight
                font.weight: Font.DemiBold
            }
            Label { color: page.theme.textMuted; text: details.entry.sent ? Qt.formatDateTime(new Date(Number(details.entry.sent)),"yyyy-MM-dd  hh:mm:ss") : "" }
            Label {
                visible: !!text
                text: page.status(details.entry) + (details.entry.deletedAt ? "  ·  " + Qt.formatDateTime(new Date(Number(details.entry.deletedAt)),"yyyy-MM-dd  hh:mm:ss") : "")
                color: page.theme.danger
            }
            ScrollView {
                ScrollBar.vertical: ChatScrollBar {}
                Layout.fillWidth: true
                Layout.fillHeight: true
                TextArea {
                    id: inputEditor
                    ContextMenu.menu: EditMenu { editor:inputEditor }
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    text: page.message(details.entry)
                    wrapMode: TextEdit.Wrap
                    color: page.theme.text
                }
            }
            RowLayout {
                ActionButton { text: qsTr("Show this chat"); onClicked: { page.category=0; page.selectRoom(details.entry.chat); details.close() } }
                Item { Layout.fillWidth: true }
                ActionButton { text: qsTr("Close"); kind: "primary"; onClicked: details.close() }
            }
        }
    }
}
