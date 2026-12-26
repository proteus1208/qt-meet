import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme"

ColumnLayout {
    id: board
    required property var notices
    required property var provider
    property bool admin: false
    property bool busy: false
    readonly property bool narrow: width<560
    property string selectedId: ""
    readonly property var current: notices.find(n=>n.id===selectedId) || null
    readonly property var pictures: (current?.attachments || []).filter(a=>a.image)
    readonly property var files: (current?.attachments || []).filter(a=>!a.image)
    readonly property Theme theme: Theme {}
    signal gallery(var items,int index)
    signal edit(var entry)
    signal reorder(var ids)
    property bool awards:false
    readonly property int selectedIndex:notices.findIndex(item=>item.id===selectedId)
    function shift(index,delta) {
        const ids=notices.map(item=>item.id)
        if (index<0 || index+delta<0 || index+delta>=ids.length) return
        ids.splice(index+delta,0,ids.splice(index,1)[0])
        reorder(ids)
    }
    signal download(var entry)
    spacing: 14
    function select(id) {
        selectedId=id
        article.positionViewAtBeginning()
        const index=notices.findIndex(n=>n.id===id)
        if (index>=0) menu.positionViewAtIndex(index,GridView.Contain)
    }
    onVisibleChanged: if (!visible) selectedId=""
    RowLayout {
        Layout.fillWidth: true
        ActionButton { visible:!!board.current; glyph:"back"; kind:"quiet"; hint:board.awards ? qsTr("All badges") : qsTr("All notices"); onClicked:board.selectedId="" }
        Label {
            Layout.fillWidth: true
            text: board.awards ? qsTr("Member badges") : board.admin ? qsTr("Published notices · %1").arg(board.notices.length) : qsTr("Notice board")
            font.pixelSize: board.admin ? 17 : 24
            font.weight: Font.DemiBold
            color: board.theme.text
        }
        ActionButton {
            visible:board.admin && !!board.current; enabled:!board.busy
            objectName:"editNotice"; text:qsTr("Edit"); glyph:"edit"; kind:"primary"
            onClicked:board.edit(board.current)
        }
        ActionButton {
            visible: board.admin && !board.current; enabled: !board.busy
            objectName: "newNotice"; text: qsTr("New notice"); glyph: "plus"; kind: "primary"
            onClicked: board.edit(null)
        }
    }
    RowLayout {
        Layout.fillWidth:true; visible:!!board.current && (board.admin || board.notices.length>1)
        ActionButton {
            kind:"quiet"; text:qsTr("Previous"); enabled:board.selectedIndex>0
            onClicked:board.select(board.notices[board.selectedIndex-1].id)
        }
        Label { text:(board.selectedIndex+1)+" / "+board.notices.length; color:board.theme.textMuted; font.weight:Font.DemiBold }
        ActionButton {
            kind:"quiet"; text:qsTr("Next"); enabled:board.selectedIndex+1<board.notices.length
            onClicked:board.select(board.notices[board.selectedIndex+1].id)
        }
        Item { Layout.fillWidth:true }
        ActionButton { visible:board.admin; text:qsTr("Move earlier"); enabled:!board.busy && board.selectedIndex>0; onClicked:board.shift(board.selectedIndex,-1) }
        ActionButton { visible:board.admin; text:qsTr("Move later"); enabled:!board.busy && board.selectedIndex+1<board.notices.length; onClicked:board.shift(board.selectedIndex,1) }
    }
    Item {
        Layout.fillWidth: true; Layout.fillHeight: true
        visible: !board.notices.length
        Label {
            anchors.centerIn: parent
            color: board.theme.textMuted
            text:board.awards ? qsTr("No badges yet") : board.busy ? qsTr("Loading notices…") : qsTr("No notices yet")
        }
    }
    component Slide: Item {
        id:layer
        required property var deck
        property int index:-1
        readonly property url link: index>=0 && layer.deck.pictures[index] ? board.provider.noticeUrl(layer.deck.pictures[index].asset) : ""
        readonly property bool showing:layer.deck.front===layer
        readonly property bool ready:main.status===Image.Ready && backdrop.status===Image.Ready
        readonly property bool failed:main.status===Image.Error || backdrop.status===Image.Error
        onReadyChanged:if (ready) Qt.callLater(layer.deck.commit)
        onFailedChanged:if (failed) Qt.callLater(layer.deck.commit)
        width:layer.deck.width; height:layer.deck.height
        opacity:showing ? 1 : 0
        z:showing ? 2 : 1
        x:showing ? 0 : width*(index%2 ? .09 : -.09)
        scale:showing ? 1 : 1.085
        Behavior on opacity { NumberAnimation { duration:350; easing.type:Easing.InOutQuad } }
        Behavior on scale { NumberAnimation { duration:500; easing.type:Easing.OutCubic } }
        Behavior on x { NumberAnimation { duration:465; easing.type:Easing.OutCubic } }
        Image {
            id:backdrop; anchors.fill:parent; source:layer.link; sourceSize:Qt.size(18,18)
            scale:layer.showing ? 1.17 : 1.03
            Behavior on scale { NumberAnimation { duration:1150; easing.type:Easing.OutCubic } }
            asynchronous:true; smooth:true; fillMode:Image.PreserveAspectCrop; opacity:0.52; autoTransform:true
        }
        Image {
            id:main; anchors.fill:parent; source:layer.link; fillMode:Image.PreserveAspectFit
            sourceSize:layer.deck.full?Qt.size(1920,1200):Qt.size(800,500)
            asynchronous:true; smooth:true; autoTransform:true
        }
    }
    component Carousel: Item {
        id:carousel
        required property var pictures
        property bool full:false
        property string noticeId
        property bool active:true
        property int slide:-1
        property int requested:-1
        property var front:null
        readonly property var spare:front===first ? second : first
        clip:true
        onActiveChanged:Qt.callLater(reset)
        onPicturesChanged:Qt.callLater(reset)
        function reset() {
            advance.stop()
            prepare.stop()
            requested=-1
            slide=-1
            front=null
            first.index=second.index=-1
            if (active && pictures.length) show(0)
        }
        function show(index) {
            if (!active || index<0 || index>=pictures.length) return
            requested=index
            if (slide===index) { requested=-1; return }
            spare.index=index
            Qt.callLater(commit)
        }
        function commit() {
            if (!active || requested<0 || spare.index!==requested) return
            if (spare.failed) {
                requested=-1
                if (pictures.length>1) advance.restart()
                return
            }
            if (!spare.ready) return
            slide=requested
            requested=-1
            front=spare
            prepare.restart()
            advance.restart()
        }
        Rectangle { anchors.fill:parent; color:"#172236" }
        // Keep the previous pair intact until both representations of its successor are ready.
        Slide { id:first; deck:carousel }
        Slide { id:second; deck:carousel }
        HoverHandler { id:over; cursorShape:Qt.PointingHandCursor }
        Timer {
            id:prepare; interval:530
            onTriggered:if (carousel.active && carousel.requested<0 && carousel.pictures.length>1)
                carousel.spare.index=(carousel.slide+1)%carousel.pictures.length
        }
        Timer {
            id:advance; interval:4500; repeat:true
            onTriggered:{
                if (!carousel.active || carousel.pictures.length<2) { stop(); return }
                if (!over.hovered && carousel.requested<0)
                    carousel.show((carousel.spare.failed ? carousel.spare.index+1 : carousel.slide+1)%carousel.pictures.length)
            }
        }
        MouseArea {
            anchors.fill:parent
            onClicked:if (!carousel.full) openArticle.restart()
            onDoubleClicked:{
                openArticle.stop()
                if (carousel.slide>=0) board.gallery(carousel.pictures.map(p=>({name:p.name||qsTr("Notice image"),url:board.provider.noticeUrl(p.asset)})),carousel.slide)
            }
            Timer { id:openArticle; interval:Qt.styleHints.mouseDoubleClickInterval; onTriggered:if (carousel.active) board.select(carousel.noticeId) }
        }
        Row {
            z:4; anchors.bottom:parent.bottom; anchors.bottomMargin:6; anchors.horizontalCenter:parent.horizontalCenter
            visible:carousel.pictures.length>1
            Repeater {
                model:carousel.pictures.length
                MouseArea {
                    required property int index
                    width:Math.min(21,carousel.width/Math.max(1,carousel.pictures.length)); height:24
                    hoverEnabled:true; cursorShape:Qt.PointingHandCursor
                    onClicked:carousel.show(index)
                    Rectangle {
                        id:dot; anchors.centerIn:parent; width:parent.index===carousel.slide?10:7; height:width; radius:width/2
                        color:"white"; opacity:parent.index===carousel.slide || parent.containsMouse ? 1 : .64
                        Behavior on width { NumberAnimation { duration:140 } }
                    }
                }
            }
        }
    }
    GridView {
        id:menu
        objectName:board.awards ? "badgeGrid" : "noticeGrid"
        visible:!board.current && count>0
        Layout.fillWidth:true; Layout.fillHeight:true; clip:true
        cellWidth:Math.floor((width-6)/Math.max(1,Math.floor(width/320)))
        cellHeight:Math.min(408,Math.max(310,cellWidth*.55+169))
        model:board.notices
        ScrollBar.vertical:ChatScrollBar {}
        delegate:Item {
            id:tile
            required property int index
            required property var modelData
            readonly property var photos:(modelData.attachments||[]).filter(a=>a.image)
            readonly property int fileCount:(modelData.attachments||[]).length-photos.length
            width:menu.cellWidth; height:menu.cellHeight
            Rectangle {
                anchors.fill:parent; anchors.rightMargin:14; anchors.bottomMargin:14
                color:board.theme.surface; radius:16; border.color:cardHover.hovered?board.theme.accent:board.theme.border
                HoverHandler { id:cardHover; cursorShape:Qt.PointingHandCursor }
                MouseArea { anchors.fill:parent; onClicked:board.select(tile.modelData.id) }
                ActionButton {
                    anchors.top:parent.top; anchors.right:parent.right; anchors.margins:12; z:5
                    visible:board.admin; enabled:!board.busy; glyph:"edit"; kind:"secondary"
                    implicitWidth:34; implicitHeight:34; hint:qsTr("Edit notice")
                    onClicked:board.edit(tile.modelData)
                }
                ColumnLayout {
                    anchors.fill:parent; anchors.margins:13; spacing:9
                    Carousel {
                        noticeId:tile.modelData.id; pictures:tile.photos; visible:pictures.length>0
                        active:menu.visible && tile.y+tile.height>menu.contentY && tile.y<menu.contentY+menu.height
                        Layout.fillWidth:true; Layout.preferredHeight:tile.height-169
                    }
                    RowLayout {
                        spacing:6; Layout.rightMargin:board.admin && !tile.photos.length ? 40 : 0
                        Glyph { name:"announce"; color:board.theme.accent; size:16 }
                        Label {
                            Layout.fillWidth:true; color:board.theme.textMuted; font.pixelSize:12
                            text:Qt.formatDateTime(new Date(Number(tile.modelData.updated_ms)),"MMM d, yyyy  hh:mm")
                        }
                        Glyph { visible:tile.fileCount>0; name:"clip"; size:16; color:board.theme.textMuted }
                        Label { visible:tile.fileCount>0; text:tile.fileCount; color:board.theme.textMuted }
                        Label { visible:board.admin; Layout.leftMargin:8; text:(tile.index+1)+" / "+board.notices.length; color:board.theme.textMuted }
                    }
                    Label {
                        Layout.fillWidth:true; text:tile.modelData.title; textFormat:Text.PlainText; color:board.theme.text
                        font.weight:Font.DemiBold; font.pixelSize:18; elide:Text.ElideRight; maximumLineCount:2; wrapMode:Text.Wrap
                    }
                    Label {
                        Layout.fillWidth:true; Layout.fillHeight:true; Layout.minimumHeight:0; clip:true
                        text:tile.modelData.body || ""; textFormat:Text.PlainText; color:board.theme.textMuted
                        elide:Text.ElideRight; wrapMode:Text.Wrap; lineHeight:1.2
                    }
                }
            }
        }
    }
    Item {
        visible:!!board.current
        Layout.fillWidth:true; Layout.fillHeight:true
        ListView {
            anchors.fill:parent
            id: article
            objectName:board.awards ? "badgeArticle" : "noticeArticle"
            clip: true
            ScrollBar.vertical: ChatScrollBar { visible: size<1 }
            header: ColumnLayout {
                width: Math.max(1,article.width-22); spacing: 12
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true; font.pixelSize: 21; font.weight: Font.DemiBold
                        objectName: "articleTitle"
                        textFormat: Text.PlainText; text: board.current?.title || ""
                        color: board.theme.text; wrapMode: Text.Wrap
                    }
                }
                Carousel {
                    objectName:board.awards ? "badgeCarousel" : "noticeCarousel"; full:true; pictures:board.pictures
                    visible:pictures.length>0; active:visible
                    Layout.fillWidth:true; Layout.preferredHeight:Math.min(475,Math.max(175,width*.54))
                }
                TextEdit {
                    Layout.fillWidth: true; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
                    visible: !!text; text: board.current?.body || ""; textFormat: TextEdit.PlainText
                    color: board.theme.text; font.pixelSize: 15
                    font.family: Qt.platform.os==="windows" ? "Segoe UI" : Qt.application.font.family
                }
                Repeater {
                    model: board.files
                    ActionButton {
                        required property var modelData
                        Layout.fillWidth: true; alignLeft: true; kind: "secondary"
                        glyph: board.admin ? "folder" : "download"; text: modelData.name
                        hint: modelData.name; enabled: !board.admin
                        onClicked: board.download(modelData)
                    }
                }
                Item { Layout.preferredHeight: 14 }
            }
        }
    }
}
