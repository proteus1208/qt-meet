import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "theme"
import "components"

Item {
    id: page
    readonly property Theme theme: Theme {}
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
        appending = !!more
        if (!more) { next = 0; results = [] }
        Admin.searchAudit(chatId,keyword.text.trim(),removed.checked,more ? next : 0)
    }
    function selectRoom(id) {
        chatId = id
        refresh(false)
    }
    function reset() {
        delay.stop()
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
        function onAuditReady(data) {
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
            else entries.positionViewAtBeginning()
        }
    }
    Label {
        visible: !Admin.running
        anchors.centerIn: parent
        text: qsTr("Start the server to review chat history.")
        color: page.theme.textMuted
    }
    RowLayout {
        anchors.fill: parent
        visible: Admin.running
        spacing: 16
        Rectangle {
            Layout.fillHeight: true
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
                    ScrollBar.vertical: ScrollBar {}
                    model: {
                        const query=roomSearch.text.trim().toLowerCase()
                        return page.rooms.filter(r => !query || String(r.id)===query.replace(/^#/,"")
                            || r.title.toLowerCase().includes(query) || page.kind(r).toLowerCase().includes(query))
                    }
                    delegate: ItemDelegate {
                        required property var modelData
                        id: room
                        width: ListView.view.width
                        height: 62
                        background: Rectangle {
                            radius: page.theme.radiusSm
                            color: room.modelData.id===page.chatId ? page.theme.accentSoft : room.hovered ? page.theme.surfaceHover : "transparent"
                        }
                        contentItem: RowLayout {
                            spacing: 8
                            Avatar { size:34; name:room.modelData.title || page.kind(room.modelData); seed:Number(room.modelData.id) }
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
                Toggle { id: removed; text: qsTr("Deleted or cleared only"); onToggled: page.refresh(false) }
                Item { Layout.fillWidth: true }
                Label { text: qsTr("%1 shown").arg(page.results.length); color: page.theme.textMuted }
            }
            ListView {
                id: entries
                objectName: "auditEntries"
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: page.results
                clip: true
                spacing: 8
                reuseItems: true
                ScrollBar.vertical: ScrollBar {}
                verticalLayoutDirection: ListView.BottomToTop
                boundsBehavior: Flickable.StopAtBounds
                topMargin: 12
                bottomMargin: 12
                delegate: Item {
                    id: entry
                    required property var modelData
                    width: entries.width-12
                    height: bubble.height
                    readonly property bool outgoing: modelData.username===page.primaryAuthor
                    Avatar {
                        id: face
                        size: 34
                        seed: entry.modelData.username.split("").reduce((n,c)=>(n*31+c.charCodeAt(0))|0,0)
                        name: entry.modelData.author
                        anchors.bottom: parent.bottom
                        x: entry.outgoing ? parent.width-width : 0
                    }
                    Rectangle {
                        id: bubble
                        x: entry.outgoing ? parent.width-width-42 : 42
                        width: Math.min(entry.width-54, Math.max(220,Math.min(entry.width*0.76,body.implicitWidth+28),
                                        Math.min(entry.width*0.76,author.implicitWidth+26)))
                        height: content.implicitHeight+20
                        radius: 15
                        bottomLeftRadius: entry.outgoing ? radius : 3
                        bottomRightRadius: entry.outgoing ? 3 : radius
                        color: hover.hovered ? page.theme.surfaceHover : entry.outgoing ? page.theme.accentSoft : page.theme.surface
                        border.color: entry.modelData.deleted ? page.theme.danger : page.theme.border
                        HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: { details.entry=entry.modelData; details.open() } }
                        Column {
                            id: content
                            x: 13; y: 10; width: parent.width-26
                            spacing: 4
                            Label {
                                id: author
                                width: parent.width
                                text: entry.modelData.author + (page.chatId ? "" : "   ·   " + page.title(entry.modelData.chat))
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                font.weight: Font.DemiBold
                                color: page.theme.accent
                                font.pixelSize: 13
                            }
                            Label {
                                id: body
                                width: parent.width
                                text: page.message(entry.modelData)
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                maximumLineCount: 12
                                elide: Text.ElideRight
                                font.pixelSize: 15
                            }
                            Label {
                                visible: !!text
                                text: page.status(entry.modelData)
                                font.pixelSize: 12
                                color: page.theme.danger
                            }
                            Label {
                                width: parent.width
                                horizontalAlignment: Text.AlignRight
                                text: Qt.formatDateTime(new Date(Number(entry.modelData.sent)), "d MMM yyyy  ·  hh:mm")
                                color: page.theme.textMuted
                                font.pixelSize: 11
                            }
                        }
                    }
                }
                footer: ActionButton {
                    width: entries.width-10
                    visible: !!page.next
                    height: visible ? 44 : 0
                    text: qsTr("Load older messages")
                    enabled: !page.busy
                    onClicked: page.refresh(true)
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
    Dialog {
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
                Layout.fillWidth: true
                Layout.fillHeight: true
                TextArea {
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    text: page.message(details.entry)
                    wrapMode: TextEdit.Wrap
                    color: page.theme.text
                }
            }
            RowLayout {
                ActionButton { text: qsTr("Show this chat"); onClicked: { page.selectRoom(details.entry.chat); details.close() } }
                Item { Layout.fillWidth: true }
                ActionButton { text: qsTr("Close"); kind: "primary"; onClicked: details.close() }
            }
        }
    }
}
