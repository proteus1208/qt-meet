import QtQuick
import QtMultimedia
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtMeet.Server
import "components"
import "theme"

ColumnLayout {
    id: page
    objectName:"adminPlans"
    readonly property Theme theme: Theme {}
    property int tab: 0
    property var planState: ({})
    property bool busy: false
    property string operation: ""
    property url artwork
    property url icon
    property var selected: ({})
    property bool failed: false
    property string feedback
    spacing: 12
    function submit(cmd) {
        if (busy || !Admin.running) return
        feedback=""
        busy=true
        operation=cmd.op
        Admin.manageAccount(0,cmd)
    }
    onVisibleChanged: if (visible) submit({op:"STATUS"})
    onTabChanged: feedback=""
    function sync() { if (visible && !busy) submit({op:"STATUS"}) }
    Connections {
        target: Admin
        function onRunningChanged() {
            page.busy=false
            page.planState={}
            if (Admin.running && page.visible) page.submit({op:"STATUS"})
        }
        function onAccountReady(uid,payload) {
            if (uid) return
            if (!page.busy || payload.adminCommand!==page.operation) { if (payload.price) page.planState=payload; return }
            page.busy=false
            page.failed=!!payload.error
            page.feedback=payload.error || (page.operation==="STATUS" ? "" : qsTr("Changes saved"))
            if (page.failed) return
            page.planState=payload
            if (page.operation==="ISSUE") { issue.close(); giftName.clear(); page.artwork=""; supply.text="1"; cost.clear() }
            if (page.operation==="EMOJI" || page.operation==="REMOVE_EMOJI") { pattern.clear(); symbol.clear(); page.icon="" }
            if (page.operation==="LIST") { listing.close(); page.selected={} }
        }
    }
    function editGift(gift) {
        page.feedback=""
        selected=gift
        forSale.text=String(gift.listed)
        asking.text=String(gift.price)
        listing.open()
    }
    AppDialog {
        id:listing; objectName:"giftListing"
        title:qsTr("Edit gift listing")
        parent:Overlay.overlay; anchors.centerIn:parent; width:Math.min(420,parent.width-32)
        contentItem:ColumnLayout {
            spacing:12
            Heading { text:page.selected.title||""; textFormat:Text.PlainText; elide:Text.ElideRight }
            Note { text:qsTr("%1 in stock · Set quantity to 0 to hide this listing.").arg(page.selected.owned||0) }
            RowLayout {
                Label { Layout.fillWidth:true; text:qsTr("Quantity for sale") }
                Field { id:forSale; Layout.preferredWidth:125; validator:IntValidator {bottom:0;top:page.selected.owned||0} }
            }
            RowLayout {
                Label { Layout.fillWidth:true; text:qsTr("Credits per gift") }
                Coin {}
                NumberField { id:asking; Layout.preferredWidth:125 }
            }
            Note { visible:page.failed && !!text; color:page.theme.danger; text:page.feedback }
            RowLayout {
                Layout.alignment:Qt.AlignRight
                ActionButton { text:qsTr("Cancel"); onClicked:listing.close() }
                ActionButton {
                    text:qsTr("Save listing"); kind:"primary"; enabled:!page.busy && asking.acceptableInput && forSale.acceptableInput
                    onClicked:page.submit({op:"LIST",item:page.selected.id,quantity:forSale.text,price:asking.text})
                }
            }
        }
    }
    AppDialog {
        id:issue; objectName:"issueGift"; parent:Overlay.overlay; anchors.centerIn:parent
        modal:true; width:Math.min(465,parent.width-28); padding:22
        background:PanelSurface {}
        contentItem:ColumnLayout {
            spacing:13
            Heading { text:qsTr("Add a gift") }
            Note { text:qsTr("Choose an image, GIF or video. The total supply is fixed once published.") }
            RowLayout {
                ActionButton { text:qsTr("Choose media"); glyph:"folder"; onClicked:choose.open() }
                Label { Layout.fillWidth:true; textFormat:Text.PlainText; elide:Text.ElideMiddle; text:String(page.artwork).split("/").pop() || qsTr("No file selected") }
            }
            Field { id:giftName; Layout.fillWidth:true; placeholderText:qsTr("Gift name"); maximumLength:80 }
            RowLayout {
                Label { text:qsTr("Copies") }
                NumberField { id:supply; Layout.fillWidth:true; text:"1"; validator:IntValidator { bottom:1; top:1000000 } }
                Coin {}
                NumberField { id:cost; Layout.fillWidth:true; placeholderText:qsTr("Price") }
            }
            Note { visible:page.failed; text:page.feedback; color:page.theme.danger }
            RowLayout {
                Layout.alignment:Qt.AlignRight
                ActionButton { text:qsTr("Cancel"); kind:"quiet"; onClicked:issue.close() }
                ActionButton {
                    text:qsTr("Publish"); kind:"primary"
                    enabled:!page.busy && !!String(page.artwork) && !!giftName.text.trim() && cost.acceptableInput && supply.acceptableInput
                    onClicked:page.submit({op:"ISSUE",source:page.artwork,title:giftName.text,quantity:supply.text,price:cost.text})
                }
            }
        }
    }
    FileDialog {
        id: choose
        nameFilters: page.tab===0 ? [qsTr("Media (*.png *.jpg *.jpeg *.gif *.mp4 *.webm *.mov)")]
                                   : [qsTr("Images (*.png *.jpg *.jpeg *.gif)")]
        onAccepted: if (page.tab===0) page.artwork=selectedFile; else page.icon=selectedFile
    }
    RowLayout {
        Layout.fillWidth: true
        Repeater {
            model: [qsTr("NFT gifts"),qsTr("Custom emoji")]
            ActionButton {
                required property int index
                required property string modelData
                objectName: "planTab-"+index
                text: modelData
                kind: index===page.tab ? "selected":"quiet"
                onClicked: page.tab=index
            }
        }
        Item { Layout.fillWidth: true }
        Label {
            Layout.fillWidth:true; elide:Text.ElideRight; maximumLineCount:1
            Layout.maximumWidth: 280; wrapMode: Text.Wrap
            color: page.failed ? page.theme.danger:page.theme.success
            text: page.busy ? qsTr("Working…") : page.feedback
        }
        ActionButton { glyph:"refresh"; hint:qsTr("Refresh"); enabled: Admin.running && !page.busy; onClicked: page.submit({op:"STATUS"}) }
    }
    Label { visible: !Admin.running; text: qsTr("Start the server to manage plans, gifts and emoji."); color: page.theme.textMuted }
    component Heading: Label { font.pixelSize: 18; font.weight: Font.DemiBold; Layout.fillWidth: true }
    component Note: Label { Layout.fillWidth: true; color: page.theme.textMuted; wrapMode: Text.Wrap; font.pixelSize: 13 }
    component NumberField: Field { implicitHeight: 39; validator: IntValidator { bottom: 1; top: 1000000000 } }
    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        visible: Admin.running
        radius: page.theme.radius
        color: page.theme.surface
        border.color: page.theme.border
        StackLayout {
            anchors.fill: parent
            anchors.margins: 14
            enabled: !page.busy && !!page.planState.price
            currentIndex: page.tab
            ColumnLayout {
                spacing:12
                RowLayout {
                    Heading { text:qsTr("Server inventory") }
                    ActionButton { objectName:"addGift"; glyph:"plus"; text:qsTr("Add gift"); kind:"primary"; onClicked:issue.open() }
                }
                GridView {
                    id:grid; objectName:"giftTiles"
                    MiddleScroll { view:grid }
                    Layout.fillWidth:true; Layout.fillHeight:true; clip:true
                    model:page.planState.items || []
                    cellWidth:Math.floor((width-6)/Math.max(1,Math.floor((width-6)/173)))
                    cellHeight:Math.min(223,cellWidth+16); cacheBuffer:0
                    ScrollBar.vertical:ChatScrollBar {}
                    delegate:ItemDelegate {
                        id:tile
                        hoverEnabled:true
                        required property var modelData
                        width:grid.cellWidth-9; height:grid.cellHeight-9; padding:10
                        background: Rectangle {
                            radius:12; color:tile.hovered ? page.theme.surfaceHover : page.theme.surfaceAlt
                            border.color:tile.hovered ? page.theme.accent : page.theme.border
                        }
                        contentItem:ColumnLayout {
                            spacing:5
                            Item {
                                Layout.fillWidth:true; Layout.fillHeight:true
                                AnimatedImage {
                                    anchors.fill:parent; fillMode:Image.PreserveAspectFit
                                    asynchronous:true; cache:false
                                    source:tile.modelData.media==="video" ? "" : tile.modelData.source || ""
                                    playing:tile.hovered && tile.modelData.media==="gif"
                                }
                                Loader {
                                    anchors.fill:parent
                                    active:tile.visible && tile.modelData.media==="video" && tile.hovered
                                    sourceComponent:Video { source:tile.modelData.source; muted:true; autoPlay:true; loops:MediaPlayer.Infinite }
                                }
                                Label { visible:tile.modelData.media==="video" && !tile.hovered; anchors.centerIn:parent; text:qsTr("Video · Hover to play") }
                            }
                            Label { text:tile.modelData.title; textFormat:Text.PlainText; Layout.fillWidth:true; elide:Text.ElideRight; font.bold:true }
                            RowLayout {
                                Coin { size:16 }
                                Label { text:tile.modelData.price; font.bold:true; elide:Text.ElideRight; Layout.fillWidth:true }
                                Label { text:qsTr("%1/%2").arg(tile.modelData.owned).arg(tile.modelData.supply); font.pixelSize:12; color:page.theme.textMuted }
                            }
                        }
                        ActionButton {
                            anchors.top:parent.top; anchors.right:parent.right; anchors.margins:12
                            z:3; implicitHeight:34; iconSize:16
                            visible:tile.hovered || hovered || tile.visualFocus
                            glyph:"edit"; text:qsTr("Edit"); kind:"primary"
                            onClicked:page.editGift(tile.modelData)
                        }
                        onClicked:page.editGift(modelData)
                    }
                }
            }
            ColumnLayout {
                spacing: 12
                Heading { text: qsTr("Custom emoji") }
                Note { text: qsTr("Members can type :pattern in chat or search the emoji picker. Use a built-in emoji or an image. Saving an existing pattern replaces it.") }
                RowLayout {
                    Field { id:pattern; Layout.fillWidth:true; maximumLength:32; placeholderText:qsTr("Search pattern") }
                    Field { id:symbol; Layout.preferredWidth:110; placeholderText:qsTr("Emoji"); enabled: !String(page.icon) }
                    ActionButton { text: String(page.icon) ? qsTr("Clear image"):qsTr("Image…"); onClicked: if (String(page.icon)) page.icon=""; else choose.open() }
                    Image { visible:!!String(page.icon); source:page.icon; Layout.preferredWidth:34; Layout.preferredHeight:34; fillMode:Image.PreserveAspectFit }
                    ActionButton { kind:"primary"; text:qsTr("Save"); enabled:!!pattern.text; onClicked:page.submit({op:"EMOJI",pattern:pattern.text,glyph:symbol.text,source:page.icon}) }
                }
                ListView {
                    Layout.fillWidth: true; Layout.fillHeight:true; clip:true; model:page.planState.emoji || []
                    ScrollBar.vertical: ChatScrollBar {}
                    delegate: RowLayout {
                        required property var modelData
                        width: ListView.view.width-12; height:54
                        Image { source:parent.modelData.picture; visible:!!source.toString(); Layout.preferredWidth:32; Layout.preferredHeight:32 }
                        Label { text:parent.modelData.glyph; font.pixelSize:24; visible:!!text }
                        Label { Layout.fillWidth:true; text:":"+parent.modelData.pattern+":" }
                        ActionButton { text:qsTr("Remove"); onClicked:page.submit({op:"REMOVE_EMOJI",pattern:parent.modelData.pattern}) }
                    }
                }
            }
        }
    }
}
