import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import QtMeet
import "theme"
import "components"
import "components/Emoji.js" as Emoji

ColumnLayout {
    id: page
    signal adminRequested()
    readonly property Theme theme: Theme {}
    readonly property var planState: Session.account
    readonly property bool premium: !!planState.premium
    property int tab: 0
    property var activeId: 0
    readonly property var goods: (planState.items || []).filter(it => tab===2 ? it.owned>0 : (planState.offers||[]).some(o=>o.item===it.id))
    readonly property var item: goods.find(it=>it.id===activeId) || goods[0] || ({})
    readonly property var offers: (planState.offers || []).filter(o => o.item===item.id)
    property string feedback
    property bool failed: false
    spacing: 14
    objectName: "walletPage"
    function refresh() { if (visible && Session.loggedIn) Session.accountAction({}) }
    onVisibleChanged: { if (visible) refresh(); else { confirm.close(); picker.close() } }
    onTabChanged: { feedback=""; activeId=0 }
    Timer { interval: 15000; repeat:true; running: page.visible && page.tab===0; onTriggered: page.refresh() }
    Connections {
        target: Session
        function onAccountResult(message,error) {
            page.feedback=message
            page.failed=error
        }
    }
    function ask(request,description) {
        confirm.command=request
        detail.text=description
        confirm.open()
    }
    Dialog {
        id: confirm
        property var command: ({})
        parent: Overlay.overlay
        anchors.centerIn: parent
        implicitWidth: 408
        modal: true
        padding: 18
        title: qsTr("Confirm purchase")
        background: PanelSurface {}
        contentItem: ColumnLayout {
            Label { id: detail; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat:Text.PlainText }
            Label { text:qsTr("Available balance · %1 credits").arg(page.planState.credits || 0); color:page.theme.textMuted }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ActionButton { text:qsTr("Cancel"); kind:"quiet"; onClicked:confirm.close() }
                ActionButton {
                    objectName:"confirmPayment"; kind:"primary"; text:qsTr("Pay %1 credits").arg((confirm.command.price||0)*(confirm.command.quantity||1))
                    enabled:!Session.accountBusy && (page.planState.credits||0)>=confirm.command.price*(confirm.command.quantity||1)
                    onClicked: { Session.accountAction(confirm.command); confirm.close() }
                }
            }
        }
    }
    EmojiPicker {
        id: picker
        objectName:"badgePicker"
        parent:Overlay.overlay
        anchors.centerIn:parent
        onPicked: symbol => Session.accountAction({op:"BADGE",badge:symbol})
    }
    component Card: Rectangle {
        radius:page.theme.radius
        color:page.theme.surface
        border.color:page.theme.border
    }
    component Heading: Label {
        font.pixelSize:18; font.weight:Font.DemiBold
        color:page.theme.text
        Layout.fillWidth:true
    }
    component Note: Label {
        Layout.fillWidth:true
        color:page.theme.textMuted
        font.pixelSize:13; wrapMode:Text.Wrap
    }
    RowLayout {
        Layout.fillWidth:true
        Heading { text:qsTr("Wallet"); font.pixelSize:26 }
        Coin { size:22 }
        Label { objectName:"walletBalance"; text: qsTr("%1 credits").arg(page.planState.credits || 0); font.pixelSize:18; font.bold:true; color:theme.accent }
        ActionButton { glyph:"refresh"; hint:qsTr("Refresh wallet"); kind:"quiet"; enabled:!Session.accountBusy; onClicked:page.refresh() }
    }
    RowLayout {
        Layout.fillWidth: true
        Repeater {
            model:[qsTr("My plan"),qsTr("NFT market"),qsTr("Collection"),qsTr("Activity")]
            ActionButton {
                required property int index
                required property string modelData
                objectName:"walletTab-"+index
                text:modelData
                kind:index===page.tab ? "selected" : "quiet"
                onClicked:page.tab=index
            }
        }
        Item { Layout.fillWidth: true }
        Label {
            Layout.maximumWidth: Math.max(125,page.width-520)
            text: Session.accountBusy ? qsTr("Updating…") : page.feedback
            textFormat: Text.PlainText
            color:page.failed ? page.theme.danger:page.theme.success
            wrapMode:Text.Wrap
        }
    }
    ScrollView {
        id: plan
        visible: page.tab===0
        Layout.fillWidth:true; Layout.fillHeight:true
        contentWidth: availableWidth
        clip:true
        ColumnLayout {
            width:plan.availableWidth-6
            spacing:16
            Rectangle {
                Layout.fillWidth:true
                implicitHeight:banner.implicitHeight+44
                radius:20
                gradient:Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position:0; color:page.premium ? "#392587":"#34316c" }
                    GradientStop { position:1; color:page.premium ? "#8d479d":"#5142ae" }
                }
                RowLayout {
                    id:banner
                    anchors.fill:parent; anchors.margins:22; spacing:18
                    Rectangle {
                        visible:page.width>730; implicitWidth:74; implicitHeight:74; radius:37
                        color:"#30ffffff"; border.color:"#55ffffff"
                        Label { anchors.centerIn:parent; text:"✦"; color:"#ffe392"; font.pixelSize:46 }
                    }
                    ColumnLayout {
                        Layout.fillWidth:true; spacing:7
                        Label { text:page.premium ? qsTr("QtMeet Premium") : qsTr("Upgrade to Premium"); color:"white"; font.pixelSize:22; font.bold:true }
                        Label {
                            Layout.fillWidth:true; wrapMode:Text.Wrap; color:"#efeaff"
                            text:page.premium ? qsTr("Unlimited monthly usage until %1").arg(Qt.formatDateTime(new Date(page.planState.until_ms),"d MMM yyyy, hh:mm"))
                                : qsTr("Unlimited monthly usage and an emoji beside your name for %1 credits every 30 days.").arg(page.planState.price || "—")
                        }
                        Label {
                            visible:page.premium
                            color:"white"; text:page.planState.renewal ? qsTr("Auto-renew · up to %1 credits").arg(page.planState.renewal) : qsTr("Auto-renew is off")
                        }
                    }
                    ColumnLayout {
                        ActionButton {
                            objectName:"buyPremium"
                            visible:!page.premium; text:qsTr("Get Premium")
                            enabled:!!page.planState.price && !Session.accountBusy
                            onClicked:page.ask({op:"BUY_PREMIUM",price:page.planState.price},qsTr("Activate Premium for 30 days? This is a one-time payment. You can opt in to automatic renewal later."))
                        }
                        ActionButton {
                            visible:page.premium
                            enabled:!Session.accountBusy
                            text:page.planState.renewal ? qsTr("Turn off renewal") : qsTr("Enable auto-renew")
                            onClicked: {
                                if (page.planState.renewal) Session.accountAction({op:"RENEWAL",enabled:false})
                                else renew.open()
                            }
                        }
                    }
                }
            }
            Card {
                visible:page.premium
                Layout.fillWidth:true
                implicitHeight:74
                RowLayout {
                    anchors.fill:parent; anchors.margins:16
                    Image { visible:!!page.planState.badge; source:Emoji.symbols.get(page.planState.badge)||""; Layout.preferredWidth:28; Layout.preferredHeight:28 }
                    Heading { text:Session.displayName; textFormat:Text.PlainText; elide:Text.ElideRight }
                    ActionButton { visible:!!page.planState.badge; text:qsTr("Clear"); kind:"quiet"; onClicked:Session.accountAction({op:"BADGE",badge:""}) }
                    ActionButton { text:qsTr("Choose name emoji"); glyph:"smile"; onClicked:picker.open() }
                }
            }
            Card {
                Layout.fillWidth:true
                implicitHeight:usage.implicitHeight+36
                ColumnLayout {
                    id:usage
                    anchors.fill:parent; anchors.margins:18; spacing:11
                    RowLayout {
                        Heading { text:page.premium ? qsTr("Monthly activity"):qsTr("30-day allowance") }
                        Label {
                            color:page.theme.textMuted
                            text:page.planState.refreshAt ? qsTr("Refreshes %1").arg(Qt.formatDateTime(new Date(Number(page.planState.refreshAt)),"d MMM yyyy, hh:mm")) : ""
                        }
                    }
                    Repeater {
                        model:page.planState.sharedMode ? [{kind:"network",unit:1,cap:page.planState.monthlyBytes,volume:page.planState.networkUsed||0}] : page.planState.limits || []
                        delegate: ColumnLayout {
                            id:line
                            required property var modelData
                            readonly property var used:modelData.unit ? modelData.volume:modelData.actions
                            readonly property bool unlimited:page.premium || modelData.cap<0
                            readonly property real remaining:Math.max(0,modelData.cap-used)
                            function format(n) { if (n>=1e9) return +(n/1e9).toFixed(3)+" GB"; if(n>=1e6) return +(n/1e6).toFixed(2)+" MB"; return modelData.unit ? page.theme.formatBytes(n) : String(n) }
                            Layout.fillWidth:true; spacing:5
                            RowLayout {
                                Label {
                                    Layout.fillWidth:true
                                    text:({network:qsTr("Network allowance"),channels:qsTr("Channels"),chat_downloads:qsTr("Chat downloads"),calls:qsTr("Calls"),meetings:qsTr("Meetings"),messages:qsTr("Messages"),files:qsTr("File uploads"),downloads:qsTr("Downloads & streams"),images:qsTr("Images sent"),videos:qsTr("Video uploads")})[line.modelData.kind]
                                }
                                Label {
                                    text:line.unlimited ? qsTr("%1 used · Unlimited").arg(line.format(line.used)) :
                                        qsTr("%1 of %2 left").arg(line.format(line.remaining)).arg(line.format(line.modelData.cap))
                                    color:line.unlimited ? page.theme.textMuted:line.remaining ? page.theme.accent:page.theme.danger
                                    font.pixelSize:13
                                }
                            }
                            Rectangle {
                                Layout.fillWidth:true; implicitHeight:5; radius:3; color:page.theme.surfaceAlt
                                Rectangle {
                                    width:parent.width*(line.unlimited ? 1 : line.remaining/Math.max(1,line.modelData.cap))
                                    height:parent.height; radius:3
                                    color:line.unlimited ? page.theme.success:page.theme.primary
                                }
                            }
                        }
                    }
                    Note {
                        text: qsTr("Always free · Admin chat, login and status updates.") + " " +
                              [qsTr("Chat"),qsTr("Folder downloads and streaming"),qsTr("Channels"),qsTr("Calls and meetings")]
                                .filter((label,i)=>page.planState.freeMask & (1<<i)).join(" · ")
                    }
                    RowLayout {
                        ActionButton { visible:!!page.planState.adminId; text:qsTr("Chat with Admin"); kind:"quiet"; onClicked:page.adminRequested() }
                        Item { Layout.fillWidth:true }
                        Coin { visible:resetButton.visible }
                        ActionButton {
                            id:resetButton; objectName:"resetUsage"
                            visible:page.planState.sharedMode===true && !page.premium && page.planState.monthlyBytes>0
                            enabled: !Session.accountBusy && page.planState.networkUsed>0
                            text:qsTr("Reset now · %1 credits").arg(page.planState.resetPrice||0)
                            onClicked:page.ask({op:"RESET_USAGE",price:page.planState.resetPrice},qsTr("Refill your allowance and start a new 30-day cycle today? Unused data will expire."))
                        }
                    }
                }
            }
        }
    }
    Dialog {
        id:renew
        title:qsTr("Enable automatic renewal?")
        parent:Overlay.overlay; anchors.centerIn:parent; implicitWidth:400; modal:true
        background:PanelSurface {}
        property var agreed:0
        onAboutToShow: agreed=page.planState.price
        contentItem:ColumnLayout {
            Label { Layout.fillWidth:true; wrapMode:Text.Wrap; text:qsTr("Pay up to %1 credits every 30 days from your balance. You can cancel at any time. Renewal stops if the price rises or your balance is too low.").arg(renew.agreed) }
        }
        standardButtons:Dialog.Cancel|Dialog.Ok
        onAccepted:Session.accountAction({op:"RENEWAL",enabled:true,price:agreed})
    }
    RowLayout {
        visible:page.tab===1 || page.tab===2
        Layout.fillWidth:true; Layout.fillHeight:true
        spacing:14
        Card {
            Layout.fillWidth:true
            Layout.preferredWidth:page.width*0.55
            Layout.fillHeight:true
            ColumnLayout {
                anchors.fill:parent; anchors.margins:16; spacing:14
                RowLayout {
                    Heading { text:page.tab===1 ? qsTr("For sale"):qsTr("My gifts") }
                    Label { text:page.goods.length===1 ? qsTr("1 edition") : qsTr("%1 editions").arg(page.goods.length); color:page.theme.textMuted; font.pixelSize:13 }
                }
                GridView {
                    id:tiles
                    objectName:"walletTiles"
                    Layout.fillWidth:true; Layout.fillHeight:true
                    clip:true; model:page.goods
                    boundsBehavior:Flickable.StopAtBounds
                    cellWidth:Math.floor(Math.max(1,width-5)/Math.max(1,Math.floor((width-5)/154)))
                    cellHeight:Math.max(177,Math.min(235,cellWidth+34))
                    ScrollBar.vertical:ScrollBar {}
                    delegate:ItemDelegate {
                        id:entry
                        required property var modelData
                        readonly property bool chosen:modelData.id===page.item.id
                        readonly property var offer:(page.planState.offers||[]).find(o=>o.item===modelData.id)
                        width:tiles.cellWidth-8; height:tiles.cellHeight-9
                        padding:10
                        HoverHandler { cursorShape:Qt.PointingHandCursor }
                        background:Rectangle {
                            radius:16
                            color:entry.chosen?page.theme.accentSoft:entry.hovered?page.theme.surfaceHover:page.theme.surfaceAlt
                            border.color:entry.chosen?page.theme.accent:"transparent"
                            border.width:entry.chosen?2:0
                            Behavior on color { ColorAnimation { duration:130 } }
                        }
                        contentItem:ColumnLayout {
                            spacing:6
                            Item {
                                Layout.fillWidth:true; Layout.fillHeight:true
                                GiftArt {
                                    id:tileImage
                                    media:entry.modelData.media
                                    anchors.fill:parent; anchors.margins:6
                                    visible:entry.modelData.media!=="video"
                                    sourceUrl:visible ? Session.collectibleUrl(entry.modelData.asset):""
                                    resolution:256; animate:entry.hovered
                                    scale:entry.hovered?1.06:1
                                    Behavior on scale { NumberAnimation { duration:150 } }
                                }
                                Glyph {
                                    visible:!tileImage.visible || tileImage.imageStatus===Image.Error
                                    anchors.centerIn:parent; size:44
                                    name:entry.modelData.media==="video"?"video":"gift"; color:page.theme.accent
                                }
                            }
                            Label {
                                Layout.fillWidth:true
                                text:entry.modelData.title; font.bold:true; font.pixelSize:15
                                textFormat:Text.PlainText; elide:Text.ElideRight
                            }
                            RowLayout {
                                Layout.fillWidth:true
                                Coin { visible:page.tab===1; size:16 }
                                Label {
                                    Layout.fillWidth:true
                                    color:page.theme.accent; font.pixelSize:12; font.weight:Font.DemiBold
                                    text:page.tab===2 ? qsTr("%1 owned · %2 listed").arg(entry.modelData.owned).arg(entry.modelData.listed)
                                          : qsTr("From %1").arg(entry.offer?.price || 0)
                                    elide:Text.ElideRight
                                }
                            }
                        }
                        onClicked:page.activeId=modelData.id
                    }
                }
            }
        }
        Card {
            Layout.preferredWidth:Math.min(460,Math.max(348,page.width*0.43))
            Layout.fillHeight:true
            Label {
                anchors.centerIn:parent; width:parent.width-40; wrapMode:Text.Wrap; horizontalAlignment:Text.AlignHCenter
                visible:!page.goods.length; color:page.theme.textMuted
                text:page.tab===1 ? qsTr("There are no gifts for sale yet."):qsTr("Gifts you buy will appear here. You can keep them or list copies for sale.")
            }
            ColumnLayout {
                anchors.fill:parent; anchors.margins:16; spacing:10; visible:!!page.item.id
                Heading { text:page.item.title||""; textFormat:Text.PlainText; elide:Text.ElideRight }
                Rectangle {
                    Layout.fillWidth:true; Layout.preferredHeight:Math.max(96,Math.min(page.height*0.34,235,page.height-430))
                    color:page.theme.rail; radius:12
                    Loader {
                        id:preview
                        anchors.fill:parent; anchors.margins:6
                        active:visible && !!page.item.asset
                        readonly property url mediaUrl: active ? Session.collectibleUrl(page.item.asset):""
                        sourceComponent:page.item.media==="video" ? videoPreview:imagePreview
                        Component {
                            id:imagePreview
                            GiftArt {
                                objectName:"giftPreview"
                                media:page.item.media || "image"
                                sourceUrl:preview.mediaUrl
                                animate:true
                                Label { anchors.centerIn:parent; visible:parent.imageStatus===Image.Error; text:qsTr("Preview unavailable") }
                            }
                        }
                        Component {
                            id:videoPreview
                            Item {
                                MediaPlayer { id:movie; source:preview.mediaUrl; videoOutput:output }
                                VideoOutput { id:output; anchors.fill:parent }
                                ActionButton {
                                    anchors.centerIn:parent; kind:"primary"; text:movie.playing ? qsTr("Pause"):qsTr("Play preview")
                                    onClicked: if (movie.playing) movie.pause(); else movie.play()
                                    opacity:movie.playing && !hovered ? 0.25:1
                                }
                            }
                        }
                    }
                }
                Note { text:qsTr("Edition of %1 · %2 owned · %3 listed by you").arg(page.item.supply||0).arg(page.item.owned||0).arg(page.item.listed||0) }
                ListView {
                    visible:page.tab===1
                    Layout.fillWidth:true; Layout.fillHeight:true; clip:true
                    model:page.offers; spacing:6
                    ScrollBar.vertical:ScrollBar {}
                    delegate:RowLayout {
                        id:offer
                        required property var modelData
                        width:ListView.view.width-10; height:58
                        ColumnLayout {
                            Label { Layout.fillWidth:true; text:offer.modelData.name; textFormat:Text.PlainText; elide:Text.ElideRight; font.bold:true }
                            RowLayout {
                                Coin { size:17 }
                                Note { text:qsTr("%1 each · %2 available").arg(offer.modelData.price).arg(offer.modelData.listed) }
                            }
                        }
                        Field {
                            id:qty; objectName:"buyQty-"+offer.modelData.seller; text:"1"; Layout.preferredWidth:70; implicitHeight:38
                            validator:IntValidator { bottom:1; top:offer.modelData.listed }
                            visible:offer.modelData.seller!==Session.userId
                        }
                        ActionButton {
                            objectName:"buyGift-"+offer.modelData.seller; kind:"primary"; text:offer.modelData.seller===Session.userId ? qsTr("My offer") : qsTr("Buy")
                            enabled:!Session.accountBusy && offer.modelData.seller!==Session.userId && qty.acceptableInput
                            onClicked:page.ask({op:"BUY",item:page.item.id,quantity:Number(qty.text),seller:offer.modelData.seller,price:offer.modelData.price},
                                qsTr("Buy %1 × %2 from %3? Ownership is recorded on this server.").arg(qty.text).arg(page.item.title).arg(offer.modelData.name))
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth:true; Layout.fillHeight:true
                    visible:page.tab===2
                    ListView {
                        visible:count>0
                        Layout.fillWidth:true
                        Layout.preferredHeight:Math.min(contentHeight,80)
                        clip:true; spacing:4
                        model:(page.planState.receipts||[]).filter(r=>r.item===page.item.id)
                        ScrollBar.vertical:ScrollBar {}
                        delegate:Label {
                            required property var modelData
                            width:ListView.view.width-8; wrapMode:Text.Wrap; textFormat:Text.PlainText
                            color:page.theme.textMuted; font.pixelSize:13
                            text:qsTr("%1 from %2 · %3").arg(modelData.quantity).arg(modelData.sender).arg(Qt.formatDateTime(new Date(Number(modelData.received_ms)),"d MMM yyyy, hh:mm"))
                        }
                    }
                    RowLayout {
                        ColumnLayout {
                            Label { text:qsTr("Copies for sale") }
                            Field { id:copies; text:String(page.item.listed||0); Layout.fillWidth:true; validator:IntValidator {bottom:0;top:page.item.owned||0} }
                        }
                        ColumnLayout {
                            RowLayout { Coin { size:17 } Label { text:qsTr("Credits per copy") } }
                            Field { id:asking; text:String(page.item.price||1); Layout.fillWidth:true; validator:IntValidator {bottom:1;top:1000000000} }
                        }
                    }
                    ActionButton {
                        Layout.fillWidth:true; kind:"primary"
                        text:Number(copies.text) ? qsTr("Save listing"):qsTr("Remove listing")
                        enabled:!Session.accountBusy && copies.acceptableInput && asking.acceptableInput && (!!Number(copies.text) || !!page.item.listed)
                        onClicked:Session.accountAction({op:"LIST",item:page.item.id,quantity:Number(copies.text),price:Number(asking.text)})
                    }
                    Item { Layout.fillHeight:true }
                }
            }
        }
    }
    Card {
        Layout.fillWidth:true; Layout.fillHeight:true
        visible:page.tab===3
        Label { anchors.centerIn:parent; visible:!history.count; text:qsTr("Your credit activity will appear here."); color:page.theme.textMuted }
        ListView {
            id:history
            anchors.fill:parent; anchors.margins:18
            model:page.planState.history||[]; clip:true
            ScrollBar.vertical:ScrollBar {}
            delegate:RowLayout {
                required property var modelData
                width:ListView.view.width-16; height:55
                Label { Layout.fillWidth:true; text:parent.modelData.reason; textFormat:Text.PlainText; elide:Text.ElideRight }
                Label { text:Qt.formatDateTime(new Date(parent.modelData.stamp),"dd MMM yyyy, hh:mm"); color:page.theme.textMuted }
                Coin { size:16 }
                Label { Layout.preferredWidth:110; horizontalAlignment:Text.AlignRight; font.bold:true; color:parent.modelData.delta>0?page.theme.success:page.theme.text; text:(parent.modelData.delta>0?"+":"")+parent.modelData.delta }
            }
        }
    }
}
