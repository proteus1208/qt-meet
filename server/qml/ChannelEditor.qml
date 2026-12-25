import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import QtQuick.Dialogs as Dialogs
import QtMeet.Server
import "components"
import "theme"

AppDialog {
    id: editor
    objectName: "channelEditor"
    readonly property Theme theme: Theme {}
    readonly property bool network: sourceType.currentIndex !== 0
    readonly property bool looping: sourceType.currentIndex === 2
    readonly property string format: looping ? "file" : formats[demux.currentIndex]
    readonly property bool tight: height<635
    readonly property bool hasTracks: videos.length>0 || audios.length>0
    readonly property bool ready: !analyzing && rows.length>0 && rows.every(r=>r.name.trim() &&
        (r.videoTrack>=0 || r.audioTracks.length>0) &&
        (r.videoTrack<0 || videos.some(v=>v.index===r.videoTrack)) &&
        r.audioTracks.every(a=>audios.some(t=>t.index===a.index)))
    readonly property var formats: ["", "mpegts", "sdp", "mov", "flv", "hls"]
    readonly property var selected: rows[selectedIndex] || null
    readonly property var choices: selected ? selected.audioTracks : []
    readonly property var preview: Admin.preview
    readonly property bool canPlay: network ? !!selected && (selected.videoTrack >= 0 || choices.length > 0)
                                            : camera.currentIndex > 0 || microphone.currentIndex > 0
    property string editId: ""
    property var rows: []
    property var videos: []
    property var audios: []
    property var suggested: []
    property bool analyzing: false
    property int selectedIndex: -1
    property int monitorIndex: 0
    property string problem: ""
    property string summary: ""
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(network ? 1170 : 820, parent.width - 32)
    height: Math.min(network ? 735 : 530, parent.height - 28)
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    padding: tight ? 14 : 20
    header: Item { implicitHeight: 0 }
    background: PanelSurface { radius: editor.theme.radius; color: editor.theme.surface; border.color: editor.theme.border }
    Overlay.modal: Rectangle { color: "#99000000" }
    onClosed: {
        preview.stop()
        analyzing = false
    }

    property var playlist:[]
    property bool shuffle:false
    function setPlaylist(files) {
        playlist=files
        const first=files[0] || ""
        if (address.text===first) return
        address.text=first
        endpointChanged()
        if (first) analyze()
    }
    function moveFile(i,delta) {
        const files=playlist.slice()
        const entry=files.splice(i,1)[0]
        if (delta) files.splice(i+delta,0,entry)
        setPlaylist(files)
    }
    function resetDrafts() {
        playlist=[]
        shuffle=false
        preview.stop()
        rows = []
        videos = []
        audios = []
        suggested = []
        problem = ""
        summary = qsTr("Analyze an endpoint to discover its video and audio tracks.")
        selectedIndex = -1
        monitorIndex = 0
    }
    function openCreate(feed) {
        editId = ""
        resetDrafts()
        sourceType.currentIndex = feed ? 1 : 0
        address.clear()
        demux.currentIndex = 0
        if (!feed) Admin.refreshSources()
        camera.currentIndex = microphone.currentIndex = 0
        localName.clear()
        rate.value = Admin.defaultChannelBitrateKbps
        open()
        if (feed) address.forceActiveFocus()
        else localName.forceActiveFocus()
    }
    function openEdit(row) {
        resetDrafts()
        editId = row.id
        sourceType.currentIndex = row.format==="file" ? 2 : row.url ? 1 : 0
        if (row.url) {
            address.text = row.url
            if (looping) {
                playlist=row.playlist?.length ? row.playlist : [row.url]
                shuffle=!!row.shuffle
            }
            demux.currentIndex = Math.max(0, formats.indexOf(row.format))
            rows = Admin.channels.filter(r => r.url === row.url && r.format === row.format)
                .map(r => ({id: r.id, name: r.name, videoTrack: r.videoTrack, videoLabel: r.videoLabel || "",
                            audioTracks: r.audioTracks || [], bitrateKbps: r.bitrateKbps}))
            includeSaved()
            select(rows.findIndex(r => r.id === row.id))
            summary = qsTr("Saved assignments. Analyze to discover additional tracks.")
        } else {
            Admin.refreshSources()
            localName.text = row.name
            camera.currentIndex = Admin.videoSourceIndexForLocation(row.videoLocation || "")
            microphone.currentIndex = Admin.audioSourceIndexForLocation(row.audioLocation || "")
            rate.value = row.bitrateKbps
        }
        open()
    }
    function includeSaved() {
        const v = videos.slice(), a = audios.slice()
        for (let r of rows) {
            if (r.videoTrack >= 0 && !v.some(t => t.index === r.videoTrack))
                v.push({index:r.videoTrack, label:r.videoLabel})
            for (let t of r.audioTracks)
                if (!a.some(item => item.index === t.index)) a.push(t)
        }
        videos = v
        audios = a
    }
    function endpointChanged() {
        preview.stop()
        videos = []
        audios = []
        suggested = []
        problem = ""
        summary = qsTr("Analyze the new address and check the assignments before saving.")
        if (!editId) { rows=[]; selectedIndex=-1 }
    }
    function openMovie() {
        openCreate(true)
        sourceType.currentIndex=2
        movie.open()
    }
    Dialogs.FileDialog {
        id: movie
        title: qsTr("Add videos to the playlist")
        fileMode:Dialogs.FileDialog.OpenFiles
        nameFilters: [qsTr("Video files (*.mp4 *.mkv *.mov *.webm *.m4v *.avi *.ts *.m2ts *.mpg *.mpeg *.flv *.wmv)")]
        onAccepted: {
            const files=editor.playlist.slice()
            for (const url of selectedFiles) if (!files.includes(url.toString())) files.push(url.toString())
            editor.setPlaylist(files)
        }
    }
    AppDialog {
        id:queueDialog
        parent:Overlay.overlay; anchors.centerIn:parent
        width:Math.min(680,parent.width-32); height:Math.min(510,parent.height-32)
        title:qsTr("Loop playlist")
        contentItem:ColumnLayout {
            spacing:12
            RowLayout {
                Toggle { text:qsTr("Shuffle each cycle"); checked:editor.shuffle; onClicked:editor.shuffle=checked }
                Item { Layout.fillWidth:true }
                ActionButton { glyph:"plus"; text:qsTr("Add videos"); enabled:!editor.analyzing; onClicked:movie.open() }
            }
            ListView {
                id:queue; Layout.fillWidth:true; Layout.fillHeight:true; clip:true; spacing:4
                model:editor.playlist
                ScrollBar.vertical: ChatScrollBar {}
                MiddleScroll { view:queue }
                Label { anchors.centerIn:parent; visible:!queue.count; text:qsTr("Add files to start a loop.") }
                delegate:RowLayout {
                    id:fileRow
                    required property string modelData
                    required property int index
                    width:queue.width-20; height:48
                    enabled:!editor.analyzing
                    Label { text:fileRow.index+1; color:editor.theme.textMuted; Layout.preferredWidth:24 }
                    Label {
                        Layout.fillWidth:true; elide:Text.ElideLeft; textFormat:Text.PlainText
                        text:{ try { return decodeURIComponent(fileRow.modelData) } catch(e) { return fileRow.modelData } }
                    }
                    ActionButton { text:"↑"; hint:qsTr("Move up"); enabled:fileRow.index>0; onClicked:editor.moveFile(fileRow.index,-1) }
                    ActionButton { text:"↓"; hint:qsTr("Move down"); enabled:fileRow.index+1<queue.count; onClicked:editor.moveFile(fileRow.index,1) }
                    ActionButton { glyph:"trash"; hint:qsTr("Remove"); kind:"quiet"; onClicked:editor.moveFile(fileRow.index,0) }
                }
            }
            RowLayout {
                Label { Layout.fillWidth:true; wrapMode:Text.Wrap; color:editor.theme.textMuted; text:qsTr("The first file defines the tracks. Use the same track order in every video.") }
                ActionButton { text:qsTr("Done"); kind:"primary"; onClicked:queueDialog.close() }
            }
        }
    }
    function analyze() {
        preview.stop()
        problem = ""
        analyzing = true
        Admin.analyzeFeed(address.text.trim(),editor.format)
    }
    Connections {
        target: Admin
        function onFeedAnalyzed(location, format, info) {
            if (!editor.visible || !editor.network || location !== address.text.trim()
                    || format !== editor.format) return
            editor.analyzing = false
            if (info.error) { editor.problem = info.error; return }
            const tracks = info.tracks || []
            editor.videos = tracks.filter(t => t.video && t.supported)
            editor.audios = tracks.filter(t => !t.video && t.supported)
            editor.summary = qsTr("%1   ·   %2 video   ·   %3 audio   ·   %4 unsupported")
                .arg(info.format).arg(editor.videos.length).arg(editor.audios.length)
                .arg(tracks.filter(t => !t.supported).length)
            let drafts = []
            for (let p of info.programs || []) {
                const name = p.name || qsTr("Program %1").arg(p.id)
                const audio = p.audios.map(i => editor.audios.find(t => t.index === i)).filter(Boolean)
                if (p.videos.length === 0 && audio.length)
                    drafts.push(editor.makeRow(name,null,audio))
                for (let i = 0; i < p.videos.length; ++i) {
                    const video = editor.videos.find(t => t.index === p.videos[i])
                    if (video) drafts.push(editor.makeRow(p.videos.length > 1 ? name + " · " + (i+1) : name,video,audio))
                }
            }
            if (!drafts.length && (editor.videos.length || editor.audios.length)) {
                if (editor.videos.length > 1) {
                    if (editor.audios.length>1) editor.summary += qsTr("   ·   No program map. Select audio for each video.")
                    drafts = editor.videos.map((v,i) => editor.makeRow(qsTr("Channel %1").arg(i+1),v,editor.audios.length===1 ? editor.audios : []))
                } else {
                    const file=address.text.replace(/\\/g,"/").split("/").pop().replace(/\.[^.]+$/,"")
                    let title=qsTr("Channel 1")
                    if (editor.looping) { try { title=decodeURIComponent(file) } catch (e) { title=file } }
                    drafts = [editor.makeRow(title,editor.videos[0],editor.audios)]
                }
            }
            if (!drafts.length) editor.problem=qsTr("No supported audio or video tracks found.")
            editor.suggested = drafts
            if (!editor.rows.length && drafts.length) {
                editor.rows = drafts
                editor.select(0)
            } else {
                const missing = editor.rows.filter(r =>
                    (r.videoTrack >= 0 && !editor.videos.some(t => t.index === r.videoTrack)) ||
                    r.audioTracks.some(a => !editor.audios.some(t => t.index === a.index)))
                // Keep the surviving choices in their original order. A removed track
                // must not stay selected invisibly and block saving the entire group.
                editor.rows=editor.rows.map(r=>{
                    const video=editor.videos.find(t=>t.index===r.videoTrack)
                    const audio=r.audioTracks.map(a=>editor.audios.find(t=>t.index===a.index)).filter(Boolean)
                    return Object.assign({},r,{videoTrack:video ? video.index : -1,videoLabel:video?.label || "",
                        audioTracks:audio.map(t=>({index:t.index,label:t.label}))})
                })
                editor.monitorIndex=0
                if (missing.length) editor.problem = qsTr("Missing tracks removed. Review %1.").arg(missing.map(r=>r.name).join(", "))
            }
        }
    }
    function makeRow(name,v,a) {
        return {id:"",name:name,videoTrack:v ? v.index : -1,videoLabel:v ? v.label : "",
                audioTracks:a.map(t=>({index:t.index,label:t.label})),bitrateKbps:Admin.defaultChannelBitrateKbps}
    }
    function select(i) {
        selectedIndex = i
        monitorIndex = 0
        if (selected) {
            titleField.text = selected.name
            rate.value = selected.bitrateKbps
            groupList.positionViewAtIndex(i,ListView.Contain)
        }
        if (preview.active) play()
    }
    function change(fields) {
        if (!selected) return
        const items = rows.slice()
        items[selectedIndex] = Object.assign({},selected,fields)
        rows = items
        problem = ""
    }
    function appendRow() {
        rows = rows.concat([makeRow(qsTr("Channel %1").arg(rows.length + 1),null,[])])
        select(rows.length-1)
        titleField.forceActiveFocus()
        titleField.selectAll()
    }
    function importMissing() {
        const extra = suggested.filter(p => !rows.some(r => p.videoTrack >= 0
                  ? p.videoTrack === r.videoTrack
                  : r.videoTrack < 0 && p.audioTracks.length && r.audioTracks.some(a=>a.index===p.audioTracks[0].index)))
        if (!extra.length) { summary = qsTr("All detected programs are already in the group."); return }
        const pos = rows.length
        rows = rows.concat(extra)
        select(pos)
    }
    function moveBy(delta) {
        const items = rows.slice()
        const pos = selectedIndex + delta
        if (pos < 0 || pos >= items.length) return
        items.splice(pos,0,items.splice(selectedIndex,1)[0])
        rows = items
        selectedIndex = pos
        groupList.positionViewAtIndex(pos,ListView.Contain)
    }
    function removeRow() {
        const items = rows.slice()
        items.splice(selectedIndex,1)
        rows = items
        select(Math.min(selectedIndex,rows.length-1))
    }
    function chooseAudio(track,primary) {
        const next = choices.filter(t => t.index !== track.index)
        if (primary) next.unshift({index:track.index,label:track.label})
        else if (next.length === choices.length) next.push({index:track.index,label:track.label})
        change({audioTracks:next})
        monitorIndex = Math.max(0,next.findIndex(t=>t.index===track.index))
        if (preview.active) play()
    }
    function play() {
        if (!canPlay) { preview.stop(); return }
        if (network) {
            const a = choices[monitorIndex]
            preview.play(address.text.trim(),editor.format,selected.videoTrack,
                         a ? a.index : -1,monitor.videoSink)
        } else Admin.previewCapture(camera.currentIndex,microphone.currentIndex,monitor.videoSink)
    }
    function save() {
        preview.stop()
        if (network) {
            problem = Admin.saveFeedGroup(editId,address.text.trim(),editor.format,looping ? rows.map(r=>Object.assign({},r,{playlist:playlist,shuffle:shuffle})) : rows)
            if (!problem) close()
        } else {
            const args = [localName.text.trim(),camera.currentIndex,microphone.currentIndex,Math.round(rate.value)]
            if (editId ? Admin.updateChannel(editId,args[0],args[1],args[2],args[3])
                       : Admin.addChannel(args[0],args[1],args[2],args[3])) close()
        }
    }
    component Caption: Label {
        color: editor.theme.textMuted
        font.pixelSize: 12
        font.weight: Font.DemiBold
        textFormat: Text.PlainText
    }

    component Track: Button {
        id: option
        required property bool audio
        required property var track
        readonly property int pos: editor.choices.findIndex(t=>t.index===track.index)
        readonly property bool selected: audio ? pos>=0 : !!editor.selected && editor.selected.videoTrack===track.index
        objectName: (audio ? "audioChoice" : "videoChoice")+track.index
        width: ListView.view.width-6
        height: editor.tight ? 35 : 41
        padding: 6
        enabled: !!editor.selected
        Accessible.name: track.label
        Accessible.checked: selected
        ToolTip.visible: hovered && name.truncated
        ToolTip.text: track.label
        ToolTip.delay: 320
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        background: Rectangle {
            radius: 8
            color: option.selected ? editor.theme.accentSoft : option.hovered ? editor.theme.surfaceHover : editor.theme.surfaceAlt
            border.color: option.visualFocus ? editor.theme.accent : "transparent"
        }
        contentItem: RowLayout {
            spacing: 7
            Rectangle {
                implicitWidth: 16; implicitHeight: 16
                radius: option.audio ? 4 : 8
                color: option.selected ? editor.theme.primary : "transparent"
                border.color: option.selected ? editor.theme.primary : editor.theme.textDim
                Glyph { visible: option.selected; name: "check"; size: 13; color: "white"; anchors.centerIn: parent }
            }
            Label {
                id: name
                Layout.fillWidth: true; Layout.minimumWidth: 0
                font.pixelSize: 12
                text: option.track.label; textFormat: Text.PlainText
                color: option.selected ? editor.theme.accent : editor.theme.text
                elide: Text.ElideRight
            }
            ActionButton {
                visible: option.audio && option.selected
                implicitHeight: 26; implicitWidth: 68; font.pixelSize: 11
                text: option.pos===0 ? qsTr("Default") : qsTr("Set first")
                kind: option.pos===0 ? "selected" : "secondary"
                hint: qsTr("Make this the default audio")
                onClicked: editor.chooseAudio(option.track,true)
            }
        }
        onClicked: {
            if (audio) { editor.chooseAudio(track,false); return }
            const remove=selected
            editor.change({videoTrack:remove ? -1 : track.index,videoLabel:remove ? "" : track.label})
            if (editor.preview.active) editor.play()
        }
    }

    contentItem: ColumnLayout {
        spacing: editor.tight ? 7 : 12
        RowLayout {
            Layout.fillWidth: true
            Glyph { name: editor.looping ? "play" : editor.network ? "live" : "video"; color: editor.theme.accent; size: 22 }
            Label {
                Layout.fillWidth: true; font.pixelSize: 20; font.weight: Font.DemiBold
                text: editor.network ? (editor.editId ? qsTr("Edit channel group") : qsTr("Build channels")) :
                      editor.editId ? qsTr("Edit channel") : qsTr("New channel")
            }
            ChoiceBox {
                id: sourceType
                objectName: "sourceType"
                visible: !editor.editId
                enabled: !editor.analyzing
                Layout.preferredWidth: 250; implicitHeight: 37
                model: [qsTr("Camera, screen or microphone"),qsTr("Network endpoint"),qsTr("Loop a video file")]
                onActivated: {
                    address.clear(); editor.resetDrafts()
                    if (!editor.network) Admin.refreshSources()
                    if (editor.looping) movie.open()
                }
            }
            ActionButton { glyph: "close"; kind: "quiet"; implicitHeight: 34; hint: qsTr("Close"); onClicked: editor.close() }
        }
        RowLayout {
            visible: editor.network
            spacing: 8
            Field {
                id: address
                objectName: "feedUrl"
                Layout.fillWidth: true
                Layout.minimumWidth: 100
                placeholderText: editor.looping ? qsTr("Choose a video on the server") : qsTr("UDP, RTSP, HTTP, HTTPS or a local SDP file")
                onTextEdited: { if (editor.looping) editor.playlist=text.trim() ? [text.trim()] : []; editor.endpointChanged() }
                onAccepted: if (analyzeBtn.enabled) editor.analyze()
                enabled: !editor.analyzing
            }
            ChoiceBox {
                id: demux
                visible: !editor.looping
                Layout.preferredWidth: 158
                model: [qsTr("Auto detect"),"MPEG-TS","SDP / RTP","MP4 / ISO BMFF","FLV","HLS"]
                onActivated: editor.endpointChanged()
                enabled: !editor.analyzing
            }
            ActionButton {
                visible: editor.looping
                glyph: "folder"; text: editor.playlist.length ? qsTr("Playlist (%1)").arg(editor.playlist.length) : qsTr("Add videos")
                enabled: !editor.analyzing
                onClicked: editor.playlist.length ? queueDialog.open() : movie.open()
            }
            ActionButton {
                id: analyzeBtn
                objectName: "analyzeFeed"
                text: editor.analyzing ? qsTr("Analyzing…") : qsTr("Analyze")
                kind: editor.hasTracks ? "secondary" : "primary"
                enabled: !!address.text.trim() && !editor.analyzing
                glyph: "search"
                onClicked: editor.analyze()
            }
        }
        Caption {
            Layout.fillWidth: true
            visible: editor.network
            text: editor.analyzing ? qsTr("Reading video, audio and program information…") :
                  editor.looping && !editor.hasTracks ? qsTr("Choose a local video. Everyone watches the same continuously repeating stream.") :
                  editor.summary + (editor.looping ? qsTr("   ·   Repeats automatically") : "")
            wrapMode: Text.Wrap
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: editor.theme.border }
        Item {
            visible: editor.network && !editor.hasTracks && !editor.rows.length
            Layout.fillHeight: true; Layout.fillWidth: true
            Row {
                anchors.centerIn: parent
                spacing: 12
                Repeater {
                    model: [
                        {icon:"search",title:qsTr("1  Find tracks"),body:qsTr("Analyze the source to list available video and audio.")},
                        {icon:"panel",title:qsTr("2  Pair tracks"),body:qsTr("Start with auto-created channels. Choose one video and any audio tracks.")},
                        {icon:"play",title:qsTr("3  Preview and save"),body:qsTr("Listen to each language and set the default for viewers.")}
                    ]
                    delegate: Rectangle {
                        required property var modelData
                        width: Math.floor((editor.availableWidth-24)/3)
                        height: 174; radius: 13; color: editor.theme.surfaceAlt
                        Column {
                            anchors.fill: parent; anchors.margins: 18; spacing: 10
                            Glyph { name: modelData.icon; color: editor.theme.accent; size: 25 }
                            Label { text: modelData.title; font.pixelSize: 16; font.weight: Font.DemiBold }
                            Label { width: parent.width; wrapMode: Text.Wrap; text: modelData.body; color: editor.theme.textMuted; font.pixelSize: 13 }
                        }
                    }
                }
            }
        }
        RowLayout {
            visible: !editor.network || editor.hasTracks || editor.rows.length>0
            spacing: editor.tight ? 10 : 16
            Layout.fillWidth: true; Layout.fillHeight: true
            ColumnLayout {
                visible: editor.network
                Layout.preferredWidth: Math.min(258,editor.width*0.23)
                Layout.fillHeight: true
                spacing: 8
                RowLayout {
                    Label { text: qsTr("Channels (%1)").arg(editor.rows.length); font.weight: Font.DemiBold; Layout.fillWidth: true }
                    ActionButton {
                        objectName: "addGroupChannel"; hint: qsTr("Add channel")
                        implicitHeight: 32; glyph: "plus"; kind: "selected"
                        onClicked: editor.appendRow()
                    }
                }
                ListView {
                    id: groupList
                    objectName: "groupList"
                    Layout.fillWidth: true; Layout.fillHeight: true
                    clip: true; spacing: 6
                    model: editor.rows
                    currentIndex: editor.selectedIndex
                    ScrollBar.vertical: ChatScrollBar {}
                    delegate: ItemDelegate {
                        id: channel
                        required property var modelData
                        required property int index
                        width: groupList.width-6; height: 64; padding: 10
                        onClicked: editor.select(index)
                        background: Rectangle {
                            radius: 10
                            color: channel.index===editor.selectedIndex ? editor.theme.accentSoft :
                                   channel.hovered ? editor.theme.surfaceHover : editor.theme.surfaceAlt
                            border.color: channel.index===editor.selectedIndex ? editor.theme.accent : "transparent"
                        }
                        contentItem: ColumnLayout {
                            spacing: 5
                            Label {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                font.weight: Font.DemiBold
                                text: (channel.index+1) + "   " + (channel.modelData.name || qsTr("Untitled"))
                                elide: Text.ElideRight
                            }
                            RowLayout {
                                Glyph { name: "video"; size: 15; color: editor.theme.textMuted }
                                Caption { text: channel.modelData.videoTrack>=0 ? channel.modelData.videoLabel.split(" · ")[0] : qsTr("None"); Layout.maximumWidth: 70; elide: Text.ElideRight }
                                Glyph { Layout.leftMargin: 10; name: "speaker"; size: 15; color: editor.theme.textMuted }
                                Caption { text: qsTr("%1 audio").arg(channel.modelData.audioTracks.length) }
                            }
                        }
                    }
                }
                RowLayout {
                    ActionButton { implicitHeight: 34; glyph:"up"; hint: qsTr("Move up"); enabled: editor.selectedIndex>0; onClicked: editor.moveBy(-1) }
                    ActionButton { objectName:"moveChannelDown"; implicitHeight: 34; glyph:"down"; hint: qsTr("Move down"); enabled: editor.selectedIndex>=0 && editor.selectedIndex<editor.rows.length-1; onClicked: editor.moveBy(1) }
                    Item { Layout.fillWidth: true }
                    ActionButton { implicitHeight: 34; glyph:"trash"; hint: qsTr("Remove channel"); ink: editor.theme.danger; kind:"quiet"; enabled: editor.rows.length>1; onClicked: editor.removeRow() }
                }
            }
            Rectangle { visible: editor.network; Layout.fillHeight: true; implicitWidth: 1; color: editor.theme.border }
            ColumnLayout {
                spacing: editor.tight ? 5 : 9
                Layout.fillHeight: true; Layout.fillWidth: true; Layout.minimumWidth: 220
                Caption { text: qsTr("Channel name") }
                Field {
                    id: titleField
                    objectName: "trackName"
                    Layout.fillWidth: true; Layout.minimumWidth: 100
                    implicitHeight: 36; visible: editor.network
                    placeholderText: qsTr("Channel name")
                    onTextEdited: editor.change({name:text})
                }
                Field { id: localName; visible: !editor.network; Layout.fillWidth: true; placeholderText: qsTr("Channel name") }
                RowLayout {
                    Glyph { name: "video"; size: 17; color: editor.theme.accent }
                    Label { text: editor.network ? qsTr("Video tracks") : qsTr("Video source"); font.weight: Font.DemiBold }
                    Caption { visible: editor.network; text: qsTr("Choose one") }
                }
                ListView {
                    id: videoList
                    objectName: "groupVideo"
                    visible: editor.network
                    clip: true; spacing: 4
                    Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredHeight: 94
                    model: editor.videos
                    delegate: Track { required property var modelData; track: modelData; audio: false }
                    ScrollBar.vertical: ChatScrollBar {}
                    Caption { anchors.centerIn: parent; visible: !videoList.count; text: qsTr("Audio only") }
                }
                ChoiceBox {
                    id: camera
                    visible: !editor.network
                    Layout.fillWidth: true
                    model: Admin.videoSourceLabels
                    onActivated: editor.preview.stop()
                }
                RowLayout {
                    Glyph { name: "speaker"; size: 17; color: editor.theme.accent }
                    Label { text: editor.network ? qsTr("Audio tracks") : qsTr("Audio source"); font.weight: Font.DemiBold }
                    Caption { visible: editor.network; text: qsTr("%1 selected").arg(editor.choices.length) }
                }
                ListView {
                    id: audioList
                    objectName: "groupAudio"
                    visible: editor.network
                    clip: true; spacing: 4
                    Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredHeight: 132
                    model: editor.audios
                    delegate: Track { required property var modelData; track: modelData; audio: true }
                    ScrollBar.vertical: ChatScrollBar {}
                    Caption { anchors.centerIn: parent; visible: !audioList.count; text: qsTr("No audio found") }
                }
                ChoiceBox {
                    id: microphone
                    visible: !editor.network
                    Layout.fillWidth: true
                    model: Admin.audioSourceLabels
                    onActivated: editor.preview.stop()
                }
                Caption { text: qsTr("Video limit  ·  %1 kbps").arg(Math.round(rate.value)) }
                ValueSlider {
                    id: rate
                    Accessible.name: qsTr("Channel bitrate")
                    Layout.fillWidth: true
                    from: 200; to: 8000; stepSize: 50
                    onMoved: if (editor.network) editor.change({bitrateKbps:Math.round(value)})
                }
            }
            Rectangle {
                Layout.preferredWidth: Math.min(348,editor.width * (editor.network ? 0.31 : 0.44))
                Layout.fillHeight: true
                color: editor.theme.surfaceAlt
                radius: editor.theme.radius
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8
                    Caption {
                        Layout.fillWidth: true
                        text: editor.preview.status || qsTr("Preview")
                        elide: Text.ElideRight
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: width * 9/16
                        Layout.maximumHeight: Math.max(76, parent.height - 195)
                        color: "#10121d"
                        radius: 8
                        Glyph {
                            anchors.centerIn: parent
                            size: 34
                            name: editor.network && editor.selected && editor.selected.videoTrack < 0 ? "music" : "video"
                            color: "#81879e"
                        }
                        VideoSurface {
                            id: monitor
                            anchors.fill: parent
                            fillMode: VideoOutput.PreserveAspectFit
                        }
                    }
                    ChoiceBox {
                        id: monitorAudio
                        objectName: "previewAudio"
                        Layout.fillWidth: true
                        visible: editor.network
                        enabled: editor.choices.length > 1
                        model: editor.choices.length ? editor.choices.map(t => t.label) : [qsTr("No audio selected")]
                        currentIndex: editor.monitorIndex
                        onActivated: i => {
                            const audible = editor.preview.audible
                            editor.monitorIndex = i
                            if (editor.preview.active) editor.play()
                            if (audible) editor.preview.listen(true)
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Glyph { name: editor.preview.audible ? "speaker" : "muted"; color: editor.theme.textMuted; size: 17 }
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 5
                            radius: 3
                            color: editor.theme.border
                            Rectangle {
                                width: parent.width * Math.sqrt(editor.preview.level)
                                height: parent.height
                                radius: 3
                                color: editor.theme.success
                                Behavior on width { NumberAnimation { duration: 75 } }
                            }
                        }
                    }
                    RowLayout {
                        spacing: 6
                        ActionButton {
                            objectName: "togglePreview"
                            text: editor.preview.active ? qsTr("Stop") : qsTr("Preview")
                            glyph: editor.preview.active ? "stop" : "play"
                            enabled: !editor.analyzing && (editor.preview.active || editor.canPlay)
                            onClicked: editor.preview.active ? editor.preview.stop() : editor.play()
                        }
                        Item { Layout.fillWidth: true }
                        ActionButton {
                            enabled: editor.preview.active && (editor.network ? editor.choices.length > 0 : microphone.currentIndex > 0)
                            text: editor.preview.audible ? qsTr("Mute") : qsTr("Listen")
                            glyph: editor.preview.audible ? "muted" : "music"
                            kind: editor.preview.audible ? "selected" : "secondary"
                            onClicked: editor.preview.listen(!editor.preview.audible)
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("Preview stops after 90 seconds. Use headphones to avoid feedback.")
                        color: editor.theme.textMuted
                        font.pixelSize: 11
                    }
                    Item { Layout.fillHeight: true }
                }
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: editor.theme.border }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ActionButton {
                objectName: "refreshDevices"
                visible: !editor.network
                text: qsTr("Refresh devices")
                onClicked: { editor.preview.stop(); Admin.refreshSources() }
            }
            ActionButton {
                visible: editor.network && editor.suggested.some(p=>!editor.rows.some(r=>p.videoTrack>=0 ? p.videoTrack===r.videoTrack : r.videoTrack<0 && p.audioTracks.length && r.audioTracks.some(a=>a.index===p.audioTracks[0].index)))
                text: qsTr("Add missing programs")
                hint: qsTr("Restore detected programs without changing existing assignments")
                onClicked: editor.importMissing()
            }
            Label {
                Layout.fillWidth: true
                Layout.maximumHeight: 46
                maximumLineCount: 2
                wrapMode: Text.Wrap
                elide: Text.ElideRight
                color: editor.theme.danger
                textFormat: Text.PlainText
                font.pixelSize: 12
                text: editor.problem || (editor.network && editor.rows.length && !editor.ready && !editor.analyzing ? qsTr("Check the channel name and selected tracks.") : "")
                ToolTip.visible: help.hovered && text.length > 0
                ToolTip.text: text
                HoverHandler { id: help }
            }
            ActionButton { text: qsTr("Cancel"); onClicked: editor.close() }
            ActionButton {
                objectName: "saveGroup"
                text: editor.network ? qsTr("Save group") : qsTr("Save channel")
                kind: "primary"
                enabled: !editor.analyzing && (editor.network ? !!address.text.trim() && editor.ready :
                                              !!localName.text.trim() && editor.canPlay)
                onClicked: editor.save()
            }
        }
    }
}
