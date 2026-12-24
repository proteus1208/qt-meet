import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import QtMeet.Server
import "components"
import "theme"

Dialog {
    id: editor
    objectName: "channelEditor"
    readonly property Theme theme: Theme {}
    readonly property bool network: sourceType.currentIndex === 1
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
    width: Math.min(network ? 1120 : 820, parent.width - 32)
    height: Math.min(network ? 692 : 530, parent.height - 28)
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    padding: 18
    header: Item { implicitHeight: 0 }
    background: PanelSurface { radius: editor.theme.radius; color: editor.theme.surface; border.color: editor.theme.border }
    Overlay.modal: Rectangle { color: "#99000000" }
    onClosed: {
        preview.stop()
        analyzing = false
    }

    function resetDrafts() {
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
        sourceType.currentIndex = row.url ? 1 : 0
        if (row.url) {
            address.text = row.url
            demux.currentIndex = Math.max(0, formats.indexOf(row.format))
            rows = Admin.channels.filter(r => r.url === row.url && r.format === row.format)
                .map(r => ({id: r.id, name: r.name, videoTrack: r.videoTrack, videoLabel: r.videoLabel,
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
        includeSaved()
    }
    function analyze() {
        preview.stop()
        problem = ""
        analyzing = true
        Admin.analyzeFeed(address.text.trim(),formats[demux.currentIndex])
    }
    Connections {
        target: Admin
        function onFeedAnalyzed(location, format, info) {
            if (!editor.visible || !editor.network || location !== address.text.trim()
                    || format !== editor.formats[demux.currentIndex]) return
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
                    editor.summary += qsTr("   ·   No program map. Assign audio manually.")
                    drafts = editor.videos.map((v,i) => editor.makeRow(qsTr("Channel %1").arg(i+1),v,[]))
                } else drafts = [editor.makeRow(qsTr("Channel 1"),editor.videos[0],editor.audios)]
            }
            editor.suggested = drafts
            if (!editor.rows.length && drafts.length) {
                editor.rows = drafts
                editor.select(0)
            } else {
                const missing = editor.rows.filter(r =>
                    (r.videoTrack >= 0 && !editor.videos.some(t => t.index === r.videoTrack)) ||
                    r.audioTracks.some(a => !editor.audios.some(t => t.index === a.index)))
                if (missing.length) editor.problem = qsTr("Some saved tracks are missing. Check %1.").arg(missing.map(r=>r.name).join(", "))
                editor.includeSaved()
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
            preview.play(address.text.trim(),formats[demux.currentIndex],selected.videoTrack,
                         a ? a.index : -1,monitor.videoSink)
        } else Admin.previewCapture(camera.currentIndex,microphone.currentIndex,monitor.videoSink)
    }
    function save() {
        preview.stop()
        if (network) {
            problem = Admin.saveFeedGroup(editId,address.text.trim(),formats[demux.currentIndex],rows)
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

    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: editor.network ? (editor.editId ? qsTr("Edit channel group") : qsTr("New channel group"))
                                     : (editor.editId ? qsTr("Edit channel") : qsTr("New channel"))
                font.pixelSize: 22
                font.weight: Font.DemiBold
                color: editor.theme.text
            }
            ChoiceBox {
                id: sourceType
                objectName: "sourceType"
                visible: !editor.editId
                Layout.preferredWidth: 258
                model: [qsTr("Camera, screen or microphone"), qsTr("Network stream")]
                onActivated: {
                    editor.preview.stop()
                    if (!editor.network && !Admin.videoSourceLabels.length) Admin.refreshSources()
                }
            }
        }
        RowLayout {
            visible: editor.network
            Layout.fillWidth: true
            spacing: 8
            Field {
                id: address
                objectName: "feedUrl"
                Layout.fillWidth: true
                Layout.preferredHeight: 42
                placeholderText: qsTr("udp://239.1.1.1:5000, RTSP, HTTP or local .sdp file")
                onTextEdited: editor.endpointChanged()
                onAccepted: if (analyzeBtn.enabled) editor.analyze()
                enabled: !editor.analyzing
            }
            ChoiceBox {
                id: demux
                Layout.preferredWidth: 166
                model: [qsTr("Auto detect"),"MPEG-TS","SDP / RTP","MP4 / ISO BMFF","FLV","HLS"]
                onActivated: editor.endpointChanged()
                enabled: !editor.analyzing
            }
            ActionButton {
                id: analyzeBtn
                objectName: "analyzeFeed"
                enabled: !!address.text.trim() && !editor.analyzing
                text: editor.analyzing ? qsTr("Analyzing…") : qsTr("Analyze")
                glyph: "search"
                onClicked: editor.analyze()
            }
        }
        Label {
            Layout.fillWidth: true
            visible: editor.network
            text: editor.summary
            textFormat: Text.PlainText
            font.pixelSize: 12
            color: editor.theme.textMuted
            elide: Text.ElideRight
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: editor.theme.border }
        RowLayout {
            spacing: 16
            Layout.fillWidth: true
            Layout.fillHeight: true
            ColumnLayout {
                visible: editor.network
                Layout.fillWidth: false
                Layout.preferredWidth: Math.min(248,editor.width * 0.24)
                Layout.fillHeight: true
                spacing: 8
                RowLayout {
                    Caption { Layout.fillWidth: true; text: qsTr("CHANNELS  ·  %1").arg(editor.rows.length) }
                    ActionButton {
                        objectName: "addGroupChannel"
                        text: qsTr("Add")
                        glyph: "plus"
                        Layout.preferredHeight: 34
                        enabled: !!(editor.videos.length || editor.audios.length)
                        onClicked: editor.appendRow()
                    }
                }
                ListView {
                    id: groupList
                    objectName: "groupList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 5
                    model: editor.rows
                    currentIndex: editor.selectedIndex
                    ScrollBar.vertical: ScrollBar {}
                    delegate: ItemDelegate {
                        id: item
                        required property var modelData
                        required property int index
                        width: ListView.view.width
                        height: 58
                        padding: 10
                        highlighted: index === editor.selectedIndex
                        onClicked: editor.select(index)
                        background: Rectangle {
                            radius: editor.theme.radiusSm
                            color: item.highlighted ? editor.theme.accentSoft : item.hovered ? editor.theme.surfaceHover : editor.theme.surfaceAlt
                        }
                        contentItem: RowLayout {
                            Label { text: item.index + 1; color: editor.theme.accent; font.bold: true; Layout.preferredWidth: 24 }
                            ColumnLayout {
                                spacing: 3
                                Label {
                                    Layout.fillWidth: true
                                    text: item.modelData.name || qsTr("Untitled")
                                    textFormat: Text.PlainText
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                    color: editor.theme.text
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: (item.modelData.videoTrack >= 0 ? qsTr("Video") : qsTr("No video"))
                                          + qsTr("  ·  %1 audio").arg(item.modelData.audioTracks.length)
                                    color: editor.theme.textMuted
                                    font.pixelSize: 11
                                }
                            }
                        }
                    }
                    Label {
                        anchors.centerIn: parent
                        width: parent.width - 24
                        visible: !groupList.count
                        text: qsTr("Analyze a feed to list its channels here.")
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: editor.theme.textDim
                    }
                }
                RowLayout {
                    spacing: 6
                    ActionButton { objectName: "moveChannelUp"; hint: qsTr("Move up"); text: "↑"; Layout.preferredWidth: 40; enabled: editor.selectedIndex > 0; onClicked: editor.moveBy(-1) }
                    ActionButton { objectName: "moveChannelDown"; hint: qsTr("Move down"); text: "↓"; Layout.preferredWidth: 40; enabled: editor.selectedIndex >= 0 && editor.selectedIndex < editor.rows.length-1; onClicked: editor.moveBy(1) }
                    ActionButton { text: qsTr("Remove"); kind: "quiet"; ink: editor.theme.danger; enabled: editor.rows.length > 1; onClicked: editor.removeRow() }
                }
            }
            Rectangle { visible: editor.network; Layout.fillHeight: true; implicitWidth: 1; color: editor.theme.border }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 7
                enabled: !editor.network || !!editor.selected
                Caption { text: qsTr("Channel name") }
                Field {
                    id: titleField
                    objectName: "trackName"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 40
                    visible: editor.network
                    placeholderText: qsTr("Channel name")
                    onTextEdited: editor.change({name:text})
                }
                Field { id: localName; visible: !editor.network; Layout.fillWidth: true; placeholderText: qsTr("Channel name") }
                Caption { text: editor.network ? qsTr("Video track") : qsTr("Video source") }
                ChoiceBox {
                    visible: editor.network
                    id: trackVideo
                    objectName: "groupVideo"
                    ToolTip.visible: hovered && currentIndex > 0
                    ToolTip.text: currentText
                    Layout.fillWidth: true
                    model: [qsTr("No video")].concat(editor.videos.map(t => t.label))
                    currentIndex: editor.selected ? editor.videos.findIndex(t=>t.index===editor.selected.videoTrack) + 1 : 0
                    onActivated: i => {
                        const v = editor.videos[i-1]
                        editor.change({videoTrack:v ? v.index : -1,videoLabel:v ? v.label : ""})
                        if (editor.preview.active) editor.play()
                    }
                }
                ChoiceBox {
                    id: camera
                    visible: !editor.network
                    Layout.fillWidth: true
                    model: Admin.videoSourceLabels
                    onActivated: editor.preview.stop()
                }
                Caption { text: editor.network ? qsTr("Audio tracks  ·  %1 selected").arg(editor.choices.length) : qsTr("Microphone or system output") }
                ChoiceBox {
                    id: microphone
                    visible: !editor.network
                    Layout.fillWidth: true
                    model: Admin.audioSourceLabels
                    onActivated: editor.preview.stop()
                }
                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 60
                    visible: editor.network
                    model: editor.audios
                    spacing: 2
                    clip: true
                    ScrollBar.vertical: ScrollBar {}
                    delegate: RowLayout {
                        id: audioRow
                        required property var modelData
                        readonly property int pos: editor.choices.findIndex(t => t.index === modelData.index)
                        width: ListView.view.width - 8
                        spacing: 4
                        height: 38
                        CheckBox {
                            id: tick
                            objectName: "audioChoice" + audioRow.modelData.index
                            checked: audioRow.pos >= 0
                            Layout.fillWidth: true
                            text: audioRow.modelData.label
                            ToolTip.visible: hovered
                            ToolTip.text: text
                            onClicked: editor.chooseAudio(audioRow.modelData,false)
                            contentItem: Text {
                                text: tick.text
                                textFormat: Text.PlainText
                                leftPadding: tick.indicator.width + 6
                                color: editor.theme.text
                                elide: Text.ElideRight
                                verticalAlignment: Text.AlignVCenter
                                font.family: "Segoe UI"
                                font.pixelSize: 13
                            }
                        }
                        ActionButton {
                            visible: audioRow.pos >= 0
                            text: audioRow.pos === 0 ? qsTr("Default") : qsTr("Set default")
                            font.pixelSize: 11
                            kind: audioRow.pos === 0 ? "selected" : "quiet"
                            Layout.preferredHeight: 30
                            onClicked: editor.chooseAudio(audioRow.modelData,true)
                        }
                    }
                    Label { visible: parent.count === 0; text: qsTr("No audio tracks"); color: editor.theme.textDim }
                }
                Item { visible: !editor.network; Layout.fillHeight: true }
                Caption { text: qsTr("Video limit  ·  %1 kbps").arg(Math.round(rate.value)) }
                ValueSlider {
                    id: rate
                    Accessible.name: qsTr("Channel bitrate")
                    Layout.fillWidth: true
                    from: 200
                    to: 8000
                    stepSize: 50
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
                visible: editor.network && editor.suggested.length > 0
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
                text: editor.problem
                ToolTip.visible: help.hovered && text.length > 0
                ToolTip.text: text
                HoverHandler { id: help }
            }
            ActionButton { text: qsTr("Cancel"); onClicked: editor.close() }
            ActionButton {
                objectName: "saveGroup"
                text: editor.network ? qsTr("Save group") : qsTr("Save channel")
                kind: "primary"
                enabled: !editor.analyzing && (editor.network ? !!address.text.trim() && editor.rows.length > 0 :
                                              !!localName.text.trim() && editor.canPlay)
                onClicked: editor.save()
            }
        }
    }
}
