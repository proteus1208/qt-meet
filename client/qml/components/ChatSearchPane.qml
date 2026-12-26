import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "../theme"

ColumnLayout {
    id: pane
    required property string term
    required property var room
    required property string roomTitle
    signal messageSelected()
    signal clearScope()
    signal chatSelected(var info)

    readonly property Theme theme: Theme {}
    readonly property bool scoped: !!room
    property int tab: 0
    property bool busy: false
    property string error: ""
    property var nextPage: 0
    property var chats: []
    property var hits: []
    readonly property var rows: chats.concat(hits)
    spacing: theme.gapSm

    // Style only our own markup. Treat authors, filenames and chat text as literal text.
    function escaped(value) {
        return value.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }
    function preview(item) {
        const prefix = scoped || item.author === item.title ? "" : item.author + " · "
        const body = item.body.replace(/\s+/g, " ")
        const find = term.replace(/\s+/g, " ")
        const pos = find ? body.toLowerCase().indexOf(find.toLowerCase()) : -1
        if (pos < 0) return escaped(prefix + body)
        const budget=Math.max(0,Math.floor((width-72)/7.5)-find.length-3)
        const author=prefix.length+5<=budget ? prefix : ""
        let start=Math.max(0,pos-Math.min(14,budget-author.length))
        if (start) {
            const boundary = body.indexOf(" ",start)
            if (boundary !== -1 && boundary < pos) start = boundary + 1
            if (body.charCodeAt(start) >= 0xDC00 && body.charCodeAt(start) <= 0xDFFF) --start
        }
        return escaped(author + (start ? "…" : "") + body.slice(start, pos))
            + '<font color="' + theme.accent + '"><b>' + escaped(body.slice(pos,pos + find.length))
            + '</b></font>' + escaped(body.slice(pos + find.length))
    }
    function when(sent) {
        const date = new Date(Number(sent))
        const now = new Date()
        return date.toDateString() === now.toDateString() ? Qt.formatTime(date,"hh:mm")
            : Qt.formatDate(date,date.getFullYear() === now.getFullYear() ? "d MMM" : "d MMM yy")
    }
    function choose(row) {
        if (row.id) { Chat.openMatch(Object.assign({},row,{term: pane.term})); messageSelected() }
        else chatSelected(row)
    }
    function openFirst() {
        if (rows.length) choose(rows[0])
    }
    function refresh() {
        if (!debounce) return
        debounce.stop()
        Chat.cancelSearch()
        error = ""
        chats = []
        hits = []
        nextPage = 0
        busy = visible && !!term
        if (busy) debounce.start()
    }
    function loadPage() {
        busy = true
        error = ""
        Chat.searchMessages(term, room, false, nextPage)
    }

    onTermChanged: refresh()
    onRoomChanged: {
        tab = 0
        refresh()
    }
    onTabChanged: refresh()
    onVisibleChanged: {
        if (!visible) tab = 0
        refresh()
    }
    Timer {
        id: debounce
        interval: 220
        onTriggered: {
            if (!pane.scoped && pane.tab !== 2)
                pane.chats = Chat.matchingChats(pane.term, pane.tab === 1)
            if (pane.tab === 1) pane.busy = false
            else pane.loadPage()
        }
    }
    Connections {
        target: Chat
        function onMatchesReady(hits, next, error) {
            if (!pane.visible) return
            pane.busy = false
            pane.error = error
            if (error) return
            const y = list.contentY
            const append = !!pane.nextPage
            pane.nextPage = next
            pane.hits = pane.hits.concat(hits)
            if (append) list.contentY = y
        }
        function onSearchInvalidated() { if (pane.visible) pane.refresh() }
        function onSpacesChanged() { if (pane.visible) pane.refresh() }
    }

    RowLayout {
        visible: !pane.scoped
        Layout.fillWidth: true
        spacing: 0
        Repeater {
            model: [qsTr("All"), qsTr("Channels"), qsTr("Messages")]
            Button {
                id: filter
                required property int index
                required property string modelData
                objectName: "searchTab-" + index
                readonly property bool selected: index === pane.tab
                Layout.fillWidth: true
                Layout.preferredWidth: index === 0 ? 48 : 88
                implicitHeight: 35
                text: modelData
                contentItem: Label {
                    text: filter.text
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    color: filter.selected ? pane.theme.accent : pane.theme.textMuted
                }
                background: Rectangle {
                    radius: pane.theme.radiusSm
                    color: filter.hovered ? pane.theme.surfaceHover : "transparent"
                    Rectangle {
                        visible: filter.selected
                        anchors.bottom: parent.bottom
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: filter.contentItem.implicitWidth
                        height: 3
                        radius: 2
                        color: pane.theme.accent
                    }
                }
                onClicked: pane.tab = index
            }
        }
    }
    ColumnLayout {
        visible: pane.scoped
        Layout.fillWidth: true
        spacing: pane.theme.gapSm
        Label {
            Layout.leftMargin: 6
            font.pixelSize: 12
            color: pane.theme.textMuted
            text: qsTr("Search messages in")
        }
        RowLayout {
            Layout.fillWidth: true
            Avatar { name: pane.roomTitle; userId:pane.room===Chat.activeConversationId ? Chat.activePeerId : 0; seed: Number(pane.room===Chat.activeConversationId ? Chat.activePeerId || pane.room : pane.room); size: 32 }
            Label {
                Layout.fillWidth: true
                font.weight: Font.DemiBold
                font.pixelSize: 15
                text: pane.roomTitle
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
            ActionButton {
                implicitHeight: 32
                glyph: "close"
                kind: "quiet"
                hint: qsTr("Search all chats")
                onClicked: pane.clearScope()
            }
        }
    }
    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: pane.theme.border }

    Item {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Column {
            visible: !list.count
            anchors.centerIn: parent
            width: parent.width - 20
            spacing: pane.theme.gap
            Glyph {
                anchors.horizontalCenter: parent.horizontalCenter
                name: "search"
                color: pane.theme.accent
                size: 34
            }
            Label {
                width: parent.width
                color: pane.theme.textMuted
                textFormat: Text.PlainText
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: pane.busy ? qsTr("Searching…") : pane.error ? pane.error :
                      !pane.term ? qsTr("Search for messages in this chat") : qsTr("No results found")
            }
            ActionButton {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: !!pane.error
                text: qsTr("Retry")
                onClicked: pane.refresh()
            }
        }
        ListView {
            id: list
            objectName: "chatSearchResults"
            anchors.fill: parent
            clip: true
            reuseItems: true
            model: pane.rows
            ScrollBar.vertical: ChatScrollBar {}
            delegate: Column {
                id: row
                required property int index
                required property var modelData
                readonly property bool message: !!modelData.id
                readonly property bool channel: modelData.kind === "channel"
                readonly property bool group: modelData.kind === "group"
                readonly property string title: pane.scoped ? modelData.author : modelData.title
                width: ListView.view.width-12
                Label {
                    visible: row.index === 0 || row.index === pane.chats.length
                    height: 26
                    verticalAlignment: Text.AlignVCenter
                    leftPadding: 6
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    color: pane.theme.textDim
                    text: row.message ? qsTr("Messages") : pane.tab === 1 ? qsTr("Channels") : qsTr("Chats")
                }
                ItemDelegate {
                    id: match
                    objectName: (row.message ? "searchHit-" : "searchRoom-") + row.index
                    width: row.width
                    height: 62
                    padding: 9
                    onClicked: pane.choose(row.modelData)
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    background: Rectangle {
                        radius: 0
                        color: row.message && row.modelData.id === Chat.searchAnchor ? pane.theme.accentSoft :
                               match.hovered || match.visualFocus ? pane.theme.surfaceHover : "transparent"
                    }
                    contentItem: RowLayout {
                        spacing: pane.theme.gapSm
                        Avatar {
                            visible: !row.modelData.picture
                            name: row.title
                            userId: Number(row.modelData.peer || 0)
                            seed: Number(row.modelData.peer || row.modelData.chat)
                            size: 38
                        }
                        Image {
                            visible: !!row.modelData.picture
                            source: row.modelData.picture || ""
                            Layout.preferredWidth: 38
                            Layout.preferredHeight: 38
                        }
                        ColumnLayout {
                            spacing: 3
                            Layout.fillWidth: true
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Glyph {
                                    visible: !pane.scoped && (row.channel || row.group)
                                    name: row.channel ? "announce" : "people"
                                    color: pane.theme.accent
                                    size: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: row.title
                                    font.pixelSize: 14
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }
                                Label {
                                    visible: row.message
                                    text: row.message ? pane.when(row.modelData.sent) : ""
                                    font.pixelSize: 11
                                    color: pane.theme.textDim
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                textFormat: row.message ? Text.StyledText : Text.PlainText
                                wrapMode: Text.Wrap
                                maximumLineCount: 1
                                elide: Text.ElideRight
                                color: row.message ? pane.theme.textMuted : pane.theme.accent
                                font.pixelSize: 13
                                text: {
                                    const item = row.modelData
                                    if (row.message) return pane.preview(item)
                                    if (row.group || row.channel)
                                        return "#" + item.chat + "  ·  " + (item.pending ? qsTr("Requested") :
                                            item.count === 1 ? (row.channel ? qsTr("1 subscriber") : qsTr("1 member")) :
                                            row.channel ? qsTr("%1 subscribers").arg(item.count) : qsTr("%1 members").arg(item.count))
                                    return item.peer ? qsTr("Personal chat") : qsTr("Meeting chat")
                                }
                            }
                        }
                    }
                }
            }
            footer: Item {
                width: list.width
                height: list.count && (pane.nextPage || pane.busy || pane.error) ? 48 : 0
                visible: height > 0
                ActionButton {
                    anchors.centerIn: parent
                    enabled: !pane.busy
                    text: pane.busy ? qsTr("Searching…") : pane.error ? qsTr("Retry") : qsTr("More results")
                    onClicked: pane.loadPage()
                }
            }
        }
    }
}
