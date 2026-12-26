import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "../theme"

Rectangle {
    id: panel
    signal closeRequested()
    signal giftRequested()
    signal senderRequested(var receipt)
    signal creditRequested()
    readonly property var peer: Chat.activePeerId
    readonly property bool personal: !!peer && peer!==Session.account.adminId
    property var gifts: []
    property var receipts: []
    function loadGifts() {
        if (visible && personal) Session.requestGifts(peer)
    }
    onPeerChanged: { gifts=[]; receipts=[]; Qt.callLater(loadGifts) }
    Connections {
        target: Session
        function onGiftsReady(user,items,records) {
            if (user!==panel.peer) return
            panel.gifts=items
            panel.receipts=records
        }
        function onAccountChanged() { if (panel.visible && !Session.accountBusy) reload.restart() }
    }
    Timer { id:reload; interval:300; onTriggered:panel.loadGifts() }
    readonly property Theme theme: Theme {}
    property string category: "image"
    property int limit: 60
    color: theme.surface
    function refresh() {
        if (visible)
            list.model = Chat.shared(category, limit)
    }
    onVisibleChanged: { Qt.callLater(refresh); Qt.callLater(loadGifts) }
    onCategoryChanged: { limit = 60; refresh() }
    Component.onCompleted: refresh()
    Connections {
        target: Chat
        function onSharedChanged() { panel.refresh() }
        function onActiveConversationChanged() { panel.limit = 60; panel.refresh() }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: panel.theme.gap
        RowLayout {
            Layout.fillWidth: true
            Label { Layout.fillWidth: true; text: panel.personal ? qsTr("Contact info") : qsTr("Shared"); font.pixelSize: 18; font.weight: Font.DemiBold }
            ActionButton { kind: "quiet"; glyph: "close"; hint: qsTr("Close"); onClicked: panel.closeRequested() }
        }
        ColumnLayout {
            visible: panel.personal
            Layout.fillWidth: true
            spacing: 8
            Avatar {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: frameTop
                Layout.bottomMargin: frameBottom
                size: panel.height>600 ? 72 : 44
                userId:panel.peer; seed: panel.peer; name: Chat.activePeerName
            }
            Label { Layout.fillWidth:true; horizontalAlignment:Text.AlignHCenter; textFormat:Text.PlainText; elide:Text.ElideRight; text:Chat.activePeerName; font.pixelSize:17; font.bold:true }
            Label { Layout.alignment:Qt.AlignHCenter; color:panel.theme.textMuted; text:panel.theme.presenceText(Chat.activePeerPresence,Chat.presenceTimes[String(Chat.activePeerId)]); font.pixelSize:12 }
            RowLayout {
                Layout.fillWidth:true
                ActionButton { Layout.fillWidth:true; kind:"selected"; glyph:"gift"; text:qsTr("Gift"); onClicked:panel.giftRequested() }
                ActionButton { Layout.fillWidth:true; kind:"selected"; glyph:"coin"; text:qsTr("Credits"); onClicked:panel.creditRequested() }
            }
            Label { text: qsTr("Owned gifts"); font.weight:Font.DemiBold; Layout.topMargin: 6 }
            Label { visible:!panel.gifts.length; text:qsTr("No gifts yet"); color:panel.theme.textDim; font.pixelSize:12 }
            ListView {
                objectName:"profileGifts"
                visible: count>0
                Layout.fillWidth:true
                Layout.preferredHeight:Math.min(contentHeight,panel.height*0.28)
                clip:true; spacing:6; model:panel.gifts
                ScrollBar.vertical:ChatScrollBar {}
                delegate:Rectangle {
                    id: gift
                    required property var modelData
                    width: ListView.view.width-5
                    height: Math.max(66,giftInfo.implicitHeight+20)
                    color: panel.theme.surfaceAlt
                    radius:12
                    Image {
                        visible:gift.modelData.media!=="video"
                        anchors.left:parent.left; anchors.leftMargin:7
                        anchors.top:parent.top; anchors.topMargin:10
                        width:42; height:42; sourceSize.width:84
                        source:visible ? Session.collectibleUrl(gift.modelData.asset) : ""
                        fillMode:Image.PreserveAspectFit; asynchronous:true
                    }
                    Glyph { visible:gift.modelData.media==="video"; x:16; y:18; name:"video"; color:panel.theme.accent; size:24 }
                    Column {
                        id:giftInfo
                        x:56; y:10; width:parent.width-64; spacing:3
                        Label { width:parent.width; text:gift.modelData.title+"  × "+gift.modelData.owned; textFormat:Text.PlainText; elide:Text.ElideRight; font.weight:Font.DemiBold }
                        Repeater {
                            model:panel.receipts.filter(r=>r.item===gift.modelData.id)
                            delegate:RowLayout {
                                id:receipt
                                required property var modelData
                                width:parent.width; spacing:7
                                Avatar {
                                    userId:receipt.modelData.sender_id; seed:userId; size:26
                                    name:receipt.modelData.sender; allowFrame:false
                                    TapHandler { onTapped:panel.senderRequested(receipt.modelData) }
                                    HoverHandler { cursorShape:Qt.PointingHandCursor }
                                }
                                Label {
                                    Layout.fillWidth:true; wrapMode:Text.Wrap; textFormat:Text.PlainText; font.pixelSize:12; color:panel.theme.textMuted
                                    text:qsTr("From %1 · ×%2").arg(receipt.modelData.sender).arg(receipt.modelData.quantity)+"\n"+Qt.formatDateTime(new Date(Number(receipt.modelData.received_ms)),"d MMM yyyy, hh:mm")
                                }
                            }
                        }
                    }
                }
            }
            Rectangle { Layout.fillWidth:true; height:1; color:panel.theme.border; Layout.topMargin:5 }
            Label { text:qsTr("Shared media"); font.weight:Font.DemiBold }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 3
            Repeater {
                model: ["image", "video", "link"]
                delegate: ActionButton {
                    required property int index
                    required property string modelData
                    text: [qsTr("Images"), qsTr("Videos"), qsTr("Links")][index]
                    font.pixelSize: 12
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    implicitHeight: 34
                    kind: modelData === panel.category ? "selected" : "quiet"
                    onClicked: panel.category = modelData
                }
            }
        }
        ListView {
            id: list
            Layout.fillHeight: true
            Layout.fillWidth: true
            clip: true
            reuseItems: true
            spacing: panel.theme.gapSm
            ScrollBar.vertical: ChatScrollBar {}
            delegate: Rectangle {
                id: row
                required property var modelData
                width: list.width
                height: panel.category === "image" ? 178 : 66
                color: panel.theme.surfaceAlt
                radius: 12
                ChatPhoto {
                    id: thumb
                    mediaChat:Chat
                    onOpenRequested:Explorer.viewImage(Chat.attachmentUrl(fileId),fileName)
                    fileName:row.modelData.name || ""
                    visible: panel.category === "image"
                    fileId: visible ? row.modelData.value : ""
                    x: 6; y: 6
                    width: parent.width - 12; height: 126
                }
                ListView.onPooled: thumb.pooled = true
                ListView.onReused: thumb.pooled = false
                RowLayout {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 7
                    height: thumb.visible ? 32 : 52
                    Label {
                        Layout.fillWidth: true
                        Layout.leftMargin: 4
                        textFormat: Text.PlainText
                        text: panel.category === "link" ? row.modelData.value : row.modelData.name
                        elide: Text.ElideMiddle
                        color: panel.category === "link" ? panel.theme.accent : panel.theme.text
                        font.pixelSize: 13
                    }
                    ActionButton {
                        implicitHeight: 32
                        glyph: panel.category === "link" ? "arrow" : panel.category === "video" ? "play" : "download"
                        hint: panel.category === "image" ? qsTr("Download image") : qsTr("Open")
                        onClicked: {
                            const id = row.modelData.value
                            if (panel.category === "link") {
                                if (/^https?:\/\//i.test(id)) Qt.openUrlExternally(id)
                            } else if (panel.category === "video") {
                                Explorer.openMedia(Chat.attachmentUrl(id), row.modelData.name)
                            } else Chat.downloadAttachment(id, row.modelData.name)
                        }
                    }
                }
            }
            Label {
                visible: list.count === 0
                anchors.centerIn: parent
                text: qsTr("Nothing shared yet")
                color: panel.theme.textDim
            }
            footer: ActionButton {
                visible: list.count >= panel.limit || Chat.hasMoreMessages
                text: qsTr("Load earlier items")
                onClicked: {
                    if (list.count >= panel.limit) { panel.limit += 60; panel.refresh() }
                    else Chat.loadMore()
                }
            }
        }
    }
}
