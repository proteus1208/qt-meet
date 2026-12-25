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
    property bool compareAfterLoad:false
    function comparePlans() {
        if (busy) { compareAfterLoad=true; return }
        if (!planState.price) { compareAfterLoad=true; sync(); return }
        feedback=""
        normal.load(planState)
        paid.load(planState)
        compare.open()
    }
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
            if (page.failed) { page.compareAfterLoad=false; return }
            page.planState=payload
            if(page.compareAfterLoad) { page.compareAfterLoad=false; if(page.visible) page.comparePlans() }
            if (page.operation==="ISSUE") { issue.close(); giftName.clear(); page.artwork=""; supply.text="1"; cost.clear() }
            if (page.operation==="EMOJI" || page.operation==="REMOVE_EMOJI") { pattern.clear(); symbol.clear(); page.icon="" }
            if (page.operation==="LIST") { listing.close(); page.selected={} }
            if (page.operation==="PLANS") compare.close()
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
    component Tier:Rectangle {
        id:tier
        required property bool premium
        readonly property int price:Number(costField.text)
        readonly property double network:limit.text ? Math.round(Number(limit.text)*1e9) : -1
        readonly property double storage:Math.round(Number(quota.text)*1e9)
        readonly property int pins:pinCount.text ? Number(pinCount.text) : -1
        readonly property bool badge:nameEmoji.checked
        readonly property bool frame:frameToggle.checked
        readonly property bool valid:costField.acceptableInput && storage>0 && quota.acceptableInput &&
            (!limit.text || limit.acceptableInput) && (!pinCount.text || pinCount.acceptableInput)
        function load(data) {
            const bytes=premium ? data.premiumBytes : data.monthlyBytes
            const cap=premium ? data.premiumPins : data.freePins
            costField.text=String(premium ? data.price : data.resetPrice)
            limit.text=bytes<0 ? "" : String(bytes/1e9)
            quota.text=String((premium ? data.storagePremium : data.storageFree)/1e9)
            pinCount.text=cap<0 ? "" : String(cap)
            nameEmoji.checked=premium ? data.premiumBadge : data.freeBadge
            frameToggle.checked=data.premiumFrame
        }
        implicitHeight:tierForm.implicitHeight+32
        Layout.fillWidth:true; Layout.minimumWidth:230; Layout.fillHeight:true
        radius:14; color:page.theme.surfaceAlt; border.color:premium ? page.theme.accent : page.theme.border
        ColumnLayout {
            id:tierForm; anchors.top:parent.top; anchors.left:parent.left; anchors.right:parent.right; anchors.margins:16
            spacing:8
            Heading { text:tier.premium ? qsTr("Premium") : qsTr("Free"); color:tier.premium ? page.theme.accent : page.theme.text }
            Note { text:tier.premium ? qsTr("Price per 30 days") : qsTr("Early reset price · both plans") }
            RowLayout { Coin {} NumberField { id:costField; Layout.fillWidth:true } }
            Note { text:qsTr("Network · GB per 30 days") }
            Field { id:limit; Layout.fillWidth:true; placeholderText:qsTr("Unlimited"); validator:DoubleValidator { locale:"C"; bottom:0; top:9000000; decimals:9; notation:DoubleValidator.StandardNotation } }
            Note { text:qsTr("File storage · GB") }
            Field { id:quota; Layout.fillWidth:true; validator:DoubleValidator { locale:"C"; bottom:0; top:9000000; decimals:9; notation:DoubleValidator.StandardNotation } }
            Note { text:qsTr("Pins · chats and messages per chat") }
            Field { id:pinCount; Layout.fillWidth:true; placeholderText:qsTr("Unlimited"); validator:IntValidator {bottom:0;top:1000000} }
            Toggle { id:nameEmoji; text:qsTr("Name emoji") }
            Toggle { id:frameToggle; visible:tier.premium; text:qsTr("Premium avatar frame") }
        }
    }
    AppDialog {
        id:compare; objectName:"planComparison"
        title:qsTr("Compare & edit plans")
        parent:Overlay.overlay; anchors.centerIn:parent
        width:Math.min(680,parent.width-36); height:Math.min(parent.height-36,tiers.implicitHeight+206)
        contentItem:ColumnLayout {
            spacing:12
            Note { text:qsTr("Leave data or pins blank for unlimited use. Zero disables them. Choose metered services in Network usage.") }
            ScrollView {
                ScrollBar.vertical: ChatScrollBar {}
                id:planScroll; Layout.fillWidth:true; Layout.fillHeight:true
                contentWidth:availableWidth; clip:true
                RowLayout {
                    id:tiers; width:planScroll.availableWidth-12; spacing:14
                    Tier { id:normal; premium:false }
                    Tier { id:paid; premium:true }
                }
            }
            Note { visible:page.failed && !!text; text:page.feedback; color:page.theme.danger }
            RowLayout {
                Layout.alignment:Qt.AlignRight
                ActionButton { text:qsTr("Cancel"); onClicked:compare.close() }
                ActionButton {
                    objectName:"savePlans"; text:qsTr("Save plans"); kind:"primary"; enabled:normal.valid && paid.valid && !page.busy
                    onClicked:page.submit({op:"PLANS",price:paid.price,resetPrice:normal.price,bytes:String(normal.network),
                        premiumBytes:String(paid.network),storageFree:String(normal.storage),storagePremium:String(paid.storage),
                        freePins:normal.pins,premiumPins:paid.pins,freeBadge:Number(normal.badge),
                        premiumBadge:Number(paid.badge),premiumFrame:Number(paid.frame)})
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
        nameFilters: page.tab===1 ? [qsTr("Media (*.png *.jpg *.jpeg *.gif *.mp4 *.webm *.mov)")]
                                   : [qsTr("Images (*.png *.jpg *.jpeg *.gif)")]
        onAccepted: if (page.tab===1) page.artwork=selectedFile; else page.icon=selectedFile
    }
    RowLayout {
        Layout.fillWidth: true
        Repeater {
            model: [qsTr("Shop"),qsTr("NFT gifts"),qsTr("Custom emoji")]
            ActionButton {
                required property int index
                required property string modelData
                objectName: "planTab-"+index
                text: modelData
                kind: index===page.tab ? "selected":"quiet"
                onClicked: page.tab=index
            }
        }
        ActionButton {
            text:qsTr("Compare & edit plans"); objectName:"editPlans"; glyph:"edit"; kind:"primary"
            enabled:!page.busy && !!page.planState.price
            onClicked:page.comparePlans()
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
    component Product:Rectangle {
        id:product
        required property bool premium
        Layout.fillWidth:true; Layout.preferredWidth:1; implicitHeight:282
        radius:18; border.color:premium ? (page.theme.dark ? "#564999" : "#c2b4fa") : page.theme.border
        readonly property color ink:premium ? (page.theme.dark ? "#cdbbff" : "#6042b0") : page.theme.accent
        gradient:Gradient {
            orientation:Gradient.Horizontal
            GradientStop { position:0; color:product.premium ? (page.theme.dark ? "#2a2254":"#efe9ff") : page.theme.surface }
            GradientStop { position:1; color:product.premium ? (page.theme.dark ? "#191e42":"#faf8ff") : page.theme.surface }
        }
        ColumnLayout {
            anchors.fill:parent; anchors.margins:20; spacing:10
            RowLayout {
                spacing:12
                Rectangle {
                    implicitWidth:44; implicitHeight:44; radius:14
                    color:product.premium ? "#724bd4" : page.theme.primary
                    Glyph { anchors.centerIn:parent; size:24; color:"white"; name:product.premium ? "star" : "refresh" }
                }
                ColumnLayout {
                    spacing:2
                    Heading { text:product.premium ? qsTr("Premium") : qsTr("Data reset"); color:page.theme.text }
                    Note { text:product.premium ? qsTr("30-day subscription") : qsTr("Free plan · One-time purchase") }
                }
            }
            RowLayout {
                spacing:8
                Coin { size:25 }
                Label {
                    objectName:product.premium ? "premiumValue" : "resetValue"
                    text:String((product.premium ? page.planState.price : page.planState.resetPrice) || 0)
                    color:page.theme.text; font.pixelSize:30; font.bold:true
                }
                Note { text:qsTr("credits") }
            }
            Rectangle { Layout.fillWidth:true; implicitHeight:1; color:product.ink; opacity:0.2 }
            Repeater {
                model:product.premium ? [(page.planState.premiumBytes<0 ? qsTr("Unlimited data") : qsTr("%1 GB data").arg(page.planState.premiumBytes/1e9))+" · "+(page.planState.premiumPins<0 ? qsTr("Unlimited pins") : qsTr("%1 pins").arg(page.planState.premiumPins)),qsTr("%1 GB of attachment storage").arg((page.planState.storagePremium||0)/1e9)] :
                    [page.planState.monthlyBytes<0 ? qsTr("Unlimited network usage") : qsTr("Restore the full %1 GB allowance").arg((page.planState.monthlyBytes||0)/1e9),qsTr("Start a new 30-day period immediately")]
                RowLayout {
                    required property string modelData
                    spacing:8
                    Glyph { name:"check"; size:16; color:product.ink }
                    Note { text:parent.modelData; color:page.theme.text }
                }
            }
            Item { Layout.fillHeight:true }
            ActionButton {
                objectName:product.premium ? "editPricing" : "editReset"
                Layout.fillWidth:true; glyph:"edit"; kind:product.premium ? "primary" : "normal"
                text:product.premium ? qsTr("Edit Premium price") : qsTr("Edit reset price and limits")
                onClicked:page.allowanceRequested()
            }
        }
    }
    component NumberField: Field { implicitHeight: 39; validator: IntValidator { bottom: 1; top: 1000000000 } }
    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        visible: Admin.running
        radius: page.theme.radius
        color: page.tab===0 ? "transparent" : page.theme.surface
        border.color: page.tab===0 ? "transparent" : page.theme.border
        StackLayout {
            anchors.fill: parent
            anchors.margins: page.tab===0 ? 0 : 18
            enabled: !page.busy && !!page.planState.price
            currentIndex: page.tab
            ScrollView {
                ScrollBar.vertical: ChatScrollBar {}
                id: settings
                clip: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: settings.availableWidth-10
                    spacing:16
                    GridLayout {
                        Layout.fillWidth:true
                        columns:width>=668 ? 2 : 1
                        columnSpacing:16; rowSpacing:14
                        Product { premium:true }
                        Product { premium:false }
                    }
                    Note { text:qsTr("Members must approve an increase before their next Premium renewal.") }
                    RowLayout {
                        Layout.fillWidth:true; spacing:10
                        Heading { text:qsTr("Gift catalog") }
                        ActionButton { text:qsTr("Manage gifts"); kind:"quiet"; onClicked:page.tab=1 }
                        ActionButton { text:qsTr("Add gift"); glyph:"plus"; kind:"primary"; onClicked:{page.tab=1;issue.open()} }
                    }
                    Rectangle {
                        visible:!(page.planState.items||[]).length
                        Layout.fillWidth:true; implicitHeight:140; radius:16; color:page.theme.surface
                        border.color:page.theme.border
                        RowLayout {
                            anchors.fill:parent; anchors.margins:22; spacing:20
                            Rectangle {
                                implicitWidth:84; implicitHeight:84; radius:42
                                color:page.theme.accentSoft
                                Glyph { anchors.centerIn:parent; size:42; color:page.theme.accent; name:"gift" }
                            }
                            ColumnLayout {
                                spacing:7
                                Heading { text:qsTr("Create your first gift") }
                                Note { text:qsTr("Choose an image, GIF or video, then set a price and the number of copies to sell.") }
                            }
                        }
                    }
                    GridLayout {
                        Layout.fillWidth:true; columnSpacing:12; rowSpacing:12
                        columns:Math.max(1,Math.floor(width/176))
                        Repeater {
                            model:(page.planState.items||[]).slice(0,Math.max(1,Math.floor(settings.availableWidth/180)))
                            ItemDelegate {
                                id:featured
                                required property var modelData
                                Layout.preferredWidth:1; Layout.fillWidth:true; Layout.maximumWidth:260
                                implicitHeight:186; padding:13
                                background:Rectangle {
                                    radius:15; color:featured.hovered ? page.theme.surfaceAlt : page.theme.surface
                                    border.color:featured.hovered ? page.theme.accent : page.theme.border
                                }
                                contentItem:ColumnLayout {
                                    Item {
                                        Layout.fillWidth:true; Layout.fillHeight:true
                                        Image {
                                            anchors.fill:parent; fillMode:Image.PreserveAspectFit; asynchronous:true
                                            sourceSize:Qt.size(184,120)
                                            source:featured.modelData.media==="video" ? "" : featured.modelData.source || ""
                                        }
                                        Glyph { anchors.centerIn:parent; visible:featured.modelData.media==="video"; name:"play"; color:page.theme.accent; size:34 }
                                    }
                                    Label { Layout.fillWidth:true; elide:Text.ElideRight; textFormat:Text.PlainText; font.bold:true; text:featured.modelData.title }
                                    RowLayout {
                                        Coin { size:17 }
                                        Label { text:featured.modelData.price; font.bold:true }
                                        Note { text:qsTr("%1 listed").arg(featured.modelData.listed); horizontalAlignment:Text.AlignRight }
                                    }
                                }
                                onClicked:{
                                    page.tab=1; page.editGift(modelData)
                                }
                            }
                        }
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
                    MiddleScroll { view:grid }
                    Layout.fillWidth:true; Layout.fillHeight:true; clip:true
                    model:page.planState.items || []
                    cellWidth:Math.floor((width-6)/Math.max(1,Math.floor((width-6)/190)))
                    cellHeight:214; cacheBuffer:0
                    ScrollBar.vertical:ChatScrollBar {}
                    delegate:ItemDelegate {
                        id:tile
                        hoverEnabled:true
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
