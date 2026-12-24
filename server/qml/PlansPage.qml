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
    signal allowanceRequested()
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
            if (!page.busy) { if (!payload.error) page.planState=payload; return }
            page.busy=false
            page.failed=!!payload.error
            page.feedback=payload.error || (page.operation==="STATUS" ? "" : qsTr("Changes saved"))
            if (page.failed) return
            page.planState=payload
            price.text=String(payload.price)
            if (page.operation==="ISSUE") { issue.close(); giftName.clear(); page.artwork=""; supply.text="1"; cost.clear() }
            if (page.operation==="EMOJI" || page.operation==="REMOVE_EMOJI") { pattern.clear(); symbol.clear(); page.icon="" }
            if (page.operation==="LIST") page.selected={}
        }
    }
    Dialog {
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
        nameFilters: page.tab===1 ? [qsTr("Media (*.png *.jpg *.jpeg *.gif *.mp4 *.webm *.mov)")]
                                   : [qsTr("Images (*.png *.jpg *.jpeg *.gif)")]
        onAccepted: if (page.tab===1) page.artwork=selectedFile; else page.icon=selectedFile
    }
    RowLayout {
        Layout.fillWidth: true
        Repeater {
            model: [qsTr("Plans & limits"),qsTr("NFT gifts"),qsTr("Custom emoji")]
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
            anchors.margins: 18
            enabled: !page.busy && !!page.planState.price
            currentIndex: page.tab
            ScrollView {
                id: settings
                clip: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: settings.availableWidth-10
                    spacing: 10
                    RowLayout {
                        Heading { text: qsTr("Premium · 30 days") }
                        Coin {}
                        NumberField { id: price; objectName:"premiumPrice"; Layout.preferredWidth: 130 }
                        Label { text: qsTr("credits") }
                        ActionButton {
                            objectName:"saveLimits"; text: qsTr("Save plan"); kind:"primary"
                            enabled:price.acceptableInput
                            onClicked:page.submit({op:"PLAN",price:price.text})
                        }
                    }
                    Note { text: qsTr("Premium removes monthly limits. An increased price requires renewed consent. Manage individual accounts under Users.") }
                    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: page.theme.border }
                    Heading { text:qsTr("Free plan · 30 days") }
                    Note { text:page.planState.monthlyBytes<0 ? qsTr("Unlimited network usage") : qsTr("%1 GB shared across metered services. No message or call count limit.").arg((page.planState.monthlyBytes||0)/1e9) }
                    RowLayout {
                        Coin {}
                        Label { text:qsTr("%1 credits per early reset").arg(page.planState.resetPrice || 0); Layout.fillWidth:true }
                        ActionButton { text:qsTr("Network allowance"); onClicked:page.allowanceRequested() }
                    }
                }
            }
            ColumnLayout {
                spacing:12
                RowLayout {
                    Heading { text:qsTr("Server inventory") }
                    ActionButton { objectName:"addGift"; text:qsTr("Add gift"); kind:"primary"; onClicked:issue.open() }
                }
                GridView {
                    id:grid; objectName:"giftTiles"
                    Layout.fillWidth:true; Layout.fillHeight:true; clip:true
                    model:page.planState.items || []
                    cellWidth:Math.floor((width-6)/Math.max(1,Math.floor((width-6)/190)))
                    cellHeight:214; cacheBuffer:0
                    ScrollBar.vertical:ScrollBar {}
                    delegate:ItemDelegate {
                        id:tile
                        required property var modelData
                        width:grid.cellWidth-9; height:grid.cellHeight-9; padding:12
                        background: Rectangle {
                            radius:12; color:tile.hovered ? page.theme.surfaceHover : page.theme.surfaceAlt
                            border.color:tile.modelData.id===page.selected.id ? page.theme.accent : page.theme.border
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
                            Label { text:qsTr("%1 of %2 in stock").arg(tile.modelData.owned).arg(tile.modelData.supply); color:page.theme.textMuted }
                            RowLayout {
                                Coin { size:16 }
                                Label { text:qsTr("%1 · %2 listed").arg(tile.modelData.price).arg(tile.modelData.listed) }
                            }
                        }
                        onClicked:{ page.selected=modelData; forSale.text=String(modelData.listed); asking.text=String(modelData.price) }
                    }
                }
                RowLayout {
                    visible:!!page.selected.id
                    Label { Layout.fillWidth:true; text:page.selected.title || ""; textFormat:Text.PlainText; elide:Text.ElideRight }
                    Label { text:qsTr("Listed") }
                    Field { id:forSale; Layout.preferredWidth:85; validator:IntValidator {bottom:0;top:page.selected.owned||0} }
                    Coin {}
                    NumberField { id:asking; Layout.preferredWidth:108 }
                    ActionButton {
                        text:qsTr("Update"); enabled:asking.acceptableInput && forSale.acceptableInput
                        onClicked:page.submit({op:"LIST",item:page.selected.id,quantity:forSale.text,price:asking.text})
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
                    ScrollBar.vertical: ScrollBar {}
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
