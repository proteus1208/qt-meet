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
    signal senderRequested(var receipt)
    MemberAwards { id:awardsDialog; entries:page.planState.awards||[] }
    function receiptFor(id,copy) {
        for (const record of planState.receipts||[]) {
            if (record.item!==id) continue
            if (copy<record.quantity) return record
            copy-=record.quantity
        }
        return null
    }
    readonly property Theme theme: Theme {}
    readonly property var planState: Session.account
    readonly property bool premium: !!planState.premium
    readonly property int daysRemaining: Math.max(0,Math.ceil(((planState.until_ms||0)-Date.now())/86400000))
    property int tab: 0
    property var activeId: 0
    property var activeSeller: -1
    property int activeCopy: -1
    readonly property var goods: planState.items || []
    readonly property var item: goods.find(it=>it.id===activeId) || ({})
    // Each seller has an independent price. Keep a range per edition in the
    // collection so a million copies do not allocate a million JS objects.
    readonly property var cards: {
        const byId = new Map(goods.map(g=>[g.id,g]))
        const ranges=[]
        let count=0
        if (tab===2) {
            for (const gift of goods) if (gift.owned>0) {
                ranges.push({gift, start:count})
                count+=Number(gift.owned)
            }
        } else if (tab===1) {
            const sales=(planState.offers||[]).filter(o=>o.listed>0 && byId.has(o.item))
            const direction=priceOrder.currentIndex===1 ? -1 : 1
            sales.sort((a,b)=>b.item-a.item || direction*(a.price-b.price) || a.seller-b.seller)
            for (const offer of sales) ranges.push({gift:byId.get(offer.item),offer,start:count++})
        }
        return {ranges,count}
    }
    function cardAt(i) {
        const ranges=cards.ranges
        let lo=0,hi=ranges.length
        while (lo<hi) {
            const mid=(lo+hi)>>1
            if (ranges[mid].start<=i) lo=mid+1
            else hi=mid
        }
        return ranges[lo-1] || {}
    }
    readonly property var offers: (planState.offers || []).filter(o => o.item===activeId && o.seller===activeSeller)
    function selectCard(gift,seller,copy) {
        activeId=gift.id
        activeSeller=seller
        activeCopy=copy
    }
    property string feedback
    property bool failed: false
    spacing: 14
    objectName: "walletPage"
    function refresh() { if (visible && Session.loggedIn) Session.accountAction({}) }
    onVisibleChanged: { if (visible) refresh(); else { giftMenu.close(); giftDetail.close(); confirm.close(); picker.close(); listing.close(); endMembership.close(); renew.close() } }
    onTabChanged: { feedback=""; activeId=0; giftDetail.close(); giftMenu.close() }
    onCardsChanged: if (activeId && !cards.ranges.some(r=>r.gift.id===activeId && (tab===2 || r.offer?.seller===activeSeller))) { giftDetail.close(); giftMenu.close(); listing.close() }
    Timer { interval: 15000; repeat:true; running: page.visible && !Session.accountBusy && !giftDetail.visible && !listing.visible && !confirm.visible; onTriggered: page.refresh() }
    Connections {
        target: Session
        function onAccountResult(message,error) {
            page.feedback=message
            page.failed=error
        }
    }
    function ask(request,description) {
        confirm.periods=1
        autoRenew.checked=!page.premium || !!page.planState.renewal
        confirm.command=request
        detail.text=description
        confirm.open()
    }
    AppDialog {
        id: confirm
        property var command: ({})
        property int periods: 1
        readonly property bool membership: command.op==="BUY_PREMIUM"
        readonly property real total: (command.price||0)*(membership ? periods : (command.quantity||1))
        parent: Overlay.overlay
        anchors.centerIn: parent
        implicitWidth: 408
        modal: true
        padding: 18
        title: qsTr("Confirm purchase")
        background: PanelSurface {}
        contentItem: ColumnLayout {
            Label { id: detail; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat:Text.PlainText }
            RowLayout {
                visible:confirm.membership
                Layout.fillWidth:true
                ActionButton { text:"−"; enabled:confirm.periods>1; onClicked:--confirm.periods; Accessible.name:qsTr("Remove 30 days") }
                Label {
                    Layout.fillWidth:true; horizontalAlignment:Text.AlignHCenter
                    text:qsTr("%1 days").arg(confirm.periods*30); font.pixelSize:18; font.bold:true
                }
                ActionButton { text:"+"; objectName:"addPremiumPeriod"; enabled:confirm.periods<120; onClicked:++confirm.periods; Accessible.name:qsTr("Add 30 days") }
            }
            Note {
                visible:confirm.membership
                text:qsTr("Paid through %1").arg(Qt.formatDateTime(new Date(Math.max(Date.now(), Number(page.planState.until_ms||0))+confirm.periods*2592000000),"d MMM yyyy, hh:mm"))
            }
            AppCheckBox {
                id:autoRenew; objectName:"renewPremium"
                visible:confirm.membership && !page.premium
                text:qsTr("Renew for %1 credits every 30 days").arg(confirm.command.price || 0)
            }
            Note {
                visible:confirm.membership
                text:page.premium ? qsTr("Your current renewal preference will stay the same.")
                     : autoRenew.checked ? qsTr("Renewal uses your balance. You can turn it off in Wallet. A price increase requires your approval.") : qsTr("One payment only.")
            }
            Label { text:qsTr("Available balance · %1 credits").arg(page.planState.credits || 0); color:page.theme.textMuted }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ActionButton { text:qsTr("Cancel"); kind:"quiet"; onClicked:confirm.close() }
                ActionButton {
                    objectName:"confirmPayment"; kind:"primary"; text:qsTr("Pay %1 credits").arg(confirm.total)
                    enabled:!Session.accountBusy && (page.planState.credits||0)>=confirm.total
                    onClicked: {
                        const request=Object.assign({},confirm.command)
                        if (confirm.membership) {
                            request.quantity=confirm.periods
                            request.enabled=autoRenew.checked
                        }
                        Session.accountAction(request)
                        confirm.close()
                    }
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
            model:[qsTr("My plan"),qsTr("Marketplace"),qsTr("Collection"),qsTr("Activity")]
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
        ScrollBar.vertical: ChatScrollBar {}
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
                            text:page.premium ? (page.daysRemaining===1 ? qsTr("1 day left") : qsTr("%1 days left").arg(page.daysRemaining))
                                  + qsTr(" · Until %1").arg(Qt.formatDateTime(new Date(page.planState.until_ms),"d MMM yyyy, hh:mm"))
                                : qsTr("%1 credits every 30 days · %2 GB storage · %3").arg(page.planState.price || "—").arg(Number(page.planState.storagePremium||0)/1e9).arg(page.planState.premiumBytes<0 ? qsTr("Unlimited data") : qsTr("%1 GB data").arg(page.planState.premiumBytes/1e9))
                        }
                        Label {
                            visible:page.premium
                            color:"white"; text:page.planState.renewal ? qsTr("Auto-renew · up to %1 credits").arg(page.planState.renewal) : qsTr("Auto-renew is off")
                        }
                    }
                    ColumnLayout {
                        ActionButton {
                            objectName:"buyPremium"; Layout.fillWidth:true; kind:"primary"
                            text:page.premium ? qsTr("Prepay more days") : qsTr("Get Premium")
                            enabled:!!page.planState.price && !Session.accountBusy
                            onClicked:page.ask({op:"BUY_PREMIUM",price:page.planState.price},qsTr("Premium costs %1 credits per 30 days. Choose how much time to buy.").arg(page.planState.price))
                        }
                        ActionButton {
                            visible:page.premium; Layout.fillWidth:true
                            enabled:!Session.accountBusy
                            text:page.planState.renewal ? qsTr("Turn off renewal") : qsTr("Enable auto-renew")
                            onClicked: {
                                if (page.planState.renewal) Session.accountAction({op:"RENEWAL",enabled:false})
                                else renew.open()
                            }
                        }
                        ActionButton {
                            objectName:"endPremium"; Layout.fillWidth:true
                            visible:page.premium
                            text:qsTr("End Premium now")
                            enabled:!Session.accountBusy
                            onClicked:endMembership.open()
                        }
                    }
                }
            }
            Card {
                Layout.fillWidth:true; implicitHeight:104
                ColumnLayout {
                    anchors.fill:parent; anchors.margins:16; spacing:10
                    RowLayout {
                        Heading { text:qsTr("Level %1").arg(page.planState.level?.number||1); color:page.theme.accent }
                        Label { text:Math.floor(page.planState.level?.progress||0)+" / "+(page.planState.level?.needed||100)+" XP"; color:page.theme.textMuted }
                        ActionButton { glyph:"star"; text:qsTr("My badges (%1)").arg(page.planState.awards?.length||0); onClicked:awardsDialog.open() }
                    }
                    Rectangle {
                        Layout.fillWidth:true; height:7; radius:4; color:page.theme.surfaceAlt
                        Rectangle { height:7; radius:4; color:page.theme.accent; width:parent.width*(page.planState.level?.progress||0)/(page.planState.level?.needed||100) }
                    }
                }
            }
            Card {
                visible:!!page.planState.allowBadge
                Layout.fillWidth:true
                implicitHeight:74
                RowLayout {
                    anchors.fill:parent; anchors.margins:16
                    Image { visible:!!page.planState.badge; sourceSize: Qt.size(28, 28); source:Emoji.symbols.get(page.planState.badge)||""; Layout.preferredWidth:28; Layout.preferredHeight:28 }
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
                        model:page.planState.sharedMode ? [{kind:"network",unit:1,cap:page.planState.networkLimit,volume:page.planState.networkUsed||0}] : page.planState.limits || []
                        delegate: ColumnLayout {
                            id:line
                            required property var modelData
                            readonly property var used:modelData.unit ? modelData.volume:modelData.actions
                            readonly property bool unlimited:modelData.cap<0
                            readonly property real remaining:Math.max(0,modelData.cap-used)
                            function format(n) { if (n>=1e9) return +(n/1e9).toFixed(3)+" GB"; if(n>=1e6) return +(n/1e6).toFixed(2)+" MB"; return modelData.unit ? page.theme.formatBytes(n) : String(n) }
                            Layout.fillWidth:true; spacing:5
                            RowLayout {
                                Label {
                                    Layout.fillWidth:true
                                    text:({network:qsTr("Network allowance"),channels:qsTr("Live streams and previews"),chat_downloads:qsTr("Chat attachments received"),calls:qsTr("Calls"),meetings:qsTr("Meetings"),messages:qsTr("Messages"),files:qsTr("Chat attachments sent"),downloads:qsTr("Shared folders · playback and downloads"),images:qsTr("Images sent"),videos:qsTr("Video uploads")})[line.modelData.kind]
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
                    Rectangle { Layout.fillWidth:true; implicitHeight:1; color:page.theme.border }
                    ColumnLayout {
                        id:stored
                        visible:cap>0; Layout.fillWidth:true; spacing:6
                        readonly property real cap:Number(page.planState.storageLimit || 0)
                        readonly property real used:Number(page.planState.storageUsed || 0)
                        function amount(n) { return n>=1e9 ? +(n/1e9).toFixed(3)+" GB" : page.theme.formatBytes(n) }
                        RowLayout {
                            Label { text:qsTr("Attachment storage"); Layout.fillWidth:true; font.weight:Font.DemiBold }
                            Label {
                                objectName:"storageUsage"
                                text:qsTr("%1 used of %2 · %3 left").arg(stored.amount(stored.used)).arg(stored.amount(stored.cap)).arg(stored.amount(Math.max(0,stored.cap-stored.used)))
                                color:stored.used>=stored.cap ? page.theme.danger : page.theme.accent
                            }
                        }
                        Rectangle {
                            Layout.fillWidth:true; implicitHeight:6; radius:3; color:page.theme.surfaceAlt
                            Rectangle {
                                height:parent.height; radius:3; color:stored.used>=stored.cap ? page.theme.danger : page.theme.primary
                                width:parent.width*Math.min(1,stored.used/Math.max(1,stored.cap))
                            }
                        }
                        Note { text:qsTr("Storage does not reset monthly. Uploads that need space remove the oldest files and leave a dated message. Each file must fit your storage limit.") }
                    }
                    Note {
                        text: {
                            const counted=page.planState.countedTraffic
                            const labels={messages:qsTr("Chat text"),images:qsTr("Chat pictures"),videos:qsTr("Chat videos"),
                                files:qsTr("Chat files and voice"),folderVideo:qsTr("Folder video"),downloads:qsTr("Other folder files"),
                                channels:qsTr("Live channels"),calls:qsTr("Calls"),meetings:qsTr("Meetings")}
                            const free=counted ? Object.keys(labels).filter(k=>counted[k]===false).map(k=>labels[k])
                                : [qsTr("Chat"),qsTr("Folder downloads and streaming"),qsTr("Live streams and previews"),qsTr("Calls and meetings")]
                                    .filter((label,i)=>page.planState.freeMask & (1<<i))
                            return qsTr("Always free · Admin chat, login and status updates.") +
                                (free.length ? "\n"+qsTr("Also free · %1").arg(free.join(" · ")) : "")
                        }
                    }
                    RowLayout {
                        ActionButton { visible:!!page.planState.adminId; text:qsTr("Chat with Admin"); kind:"quiet"; onClicked:page.adminRequested() }
                        Item { Layout.fillWidth:true }
                        Coin { visible:resetButton.visible }
                        ActionButton {
                            id:resetButton; objectName:"resetUsage"
                            visible:page.planState.sharedMode===true && page.planState.networkLimit>0
                            enabled: !Session.accountBusy && page.planState.networkUsed>0
                            text:qsTr("Reset now · %1 credits").arg(page.planState.resetPrice||0)
                            onClicked:page.ask({op:"RESET_USAGE",price:page.planState.resetPrice},qsTr("Refill your allowance and start a new 30-day cycle today? Unused data will expire."))
                        }
                    }
                }
            }
        }
    }
    AppDialog {
        id:endMembership
        title:qsTr("End Premium immediately?")
        parent:Overlay.overlay; anchors.centerIn:parent; implicitWidth:440
        confirmLabel:qsTr("End Premium"); destructive:true
        contentItem:ColumnLayout {
            spacing:12
            Label {
                Layout.fillWidth:true; wrapMode:Text.Wrap
                text:qsTr("You will lose your remaining prepaid days without a refund. To keep them, turn off renewal instead.")
            }
            Note {
                text:qsTr("Free storage of %1 GB applies immediately. Existing files stay until the normal cleanup policy applies.").arg(Number(page.planState.storageFree||0)/1e9)
            }
            Note {
                visible:page.planState.freePins>=0
                text:qsTr("Only the first %1 pinned chats and your first %1 pins per conversation will remain.").arg(page.planState.freePins)
            }
        }
        onAccepted:Session.accountAction({op:"END_PREMIUM"})
    }
    AppDialog {
        id:renew
        title:qsTr("Enable automatic renewal?")
        parent:Overlay.overlay; anchors.centerIn:parent; implicitWidth:400; modal:true
        background:PanelSurface {}
        property var agreed:0
        onAboutToShow: agreed=page.planState.price
        contentItem:ColumnLayout {
            Label { Layout.fillWidth:true; wrapMode:Text.Wrap; text:qsTr("Pay up to %1 credits every 30 days from your balance. You can cancel at any time. Renewal stops if the price rises or your balance is too low.").arg(renew.agreed) }
        }
        confirmLabel:qsTr("Enable renewal")
        onAccepted:Session.accountAction({op:"RENEWAL",enabled:true,price:agreed})
    }
    RowLayout {
        visible:page.tab===1 || page.tab===2
        Layout.fillWidth:true; Layout.fillHeight:true
        spacing:14
        Card {
            Layout.fillWidth:true
            Layout.fillHeight:true
            Label {
                anchors.centerIn:parent; width:parent.width-40; wrapMode:Text.Wrap; horizontalAlignment:Text.AlignHCenter
                visible:!page.cards.count; color:page.theme.textMuted
                text:page.tab===1 ? qsTr("There are no gifts for sale yet."):qsTr("Gifts you buy will appear here. You can keep them or list copies for sale.")
            }

            ColumnLayout {
                anchors.fill:parent; anchors.margins:16; spacing:14
                RowLayout {
                    Heading { text:page.tab===1 ? qsTr("For sale"):qsTr("My gifts") }
                    ChoiceBox {
                        id:priceOrder; objectName:"giftPriceOrder"; visible:page.tab===1
                        model:[qsTr("Lowest price first"),qsTr("Highest price first")]
                        implicitHeight:36; implicitWidth:174
                    }
                }
                GridView {
                    id:tiles
                    objectName:"walletTiles"
                    Layout.fillWidth:true; Layout.fillHeight:true
                    clip:true; model:page.cards.count
                    boundsBehavior:Flickable.StopAtBounds
                    cellWidth:Math.floor(Math.max(1,width-5)/Math.max(1,Math.floor((width-5)/154)))
                    cellHeight:Math.min(216,cellWidth+19)
                    ScrollBar.vertical:ChatScrollBar {}
                    delegate:ItemDelegate {
                        id:entry
                        readonly property var card:page.cardAt(index)
                        readonly property var modelData:card.gift || ({})
                        readonly property int copyIndex:index-(card.start||0)
                        readonly property var receipt:page.tab===2 ? page.receiptFor(modelData.id,copyIndex) : null
                        Avatar {
                            visible:!!entry.receipt; size:30; z:4
                            userId:entry.receipt?.sender_id || 0; seed:userId; name:entry.receipt?.sender || ""
                            anchors.left:parent.left; anchors.top:parent.top; anchors.margins:10
                            ToolTip.visible:receiptHover.hovered
                            ToolTip.text:qsTr("From %1").arg(name)
                            HoverHandler { id:receiptHover; cursorShape:Qt.PointingHandCursor }
                            MouseArea { anchors.fill:parent; onClicked:page.senderRequested(entry.receipt) }
                        }
                        readonly property var seller:card.offer?.seller ?? -1
                        readonly property bool listed:page.tab===2 ? copyIndex<modelData.listed : seller===Session.userId
                        objectName:"giftCard-"+index
                        required property int index
                        readonly property bool chosen:(giftMenu.visible || giftDetail.visible) && modelData.id===page.activeId && seller===page.activeSeller && copyIndex===page.activeCopy
                        readonly property var offer:card.offer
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
                                    anchors.fill:parent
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
                            RowLayout {
                                Layout.fillWidth:true; spacing:4
                                Label {
                                    Layout.fillWidth:true; Layout.minimumWidth:0
                                    text:entry.modelData.title || ""; font.bold:true; font.pixelSize:14
                                    textFormat:Text.PlainText; elide:Text.ElideRight
                                    HoverHandler { id:nameHover }
                                    ToolTip.visible:nameHover.hovered
                                    ToolTip.text:text
                                }
                                Coin { visible:!!entry.offer || entry.listed; size:15 }
                                Label {
                                    visible:!!entry.offer || entry.listed
                                    text:String(entry.offer?.price ?? entry.modelData.price ?? "")
                                    color:page.theme.accent; font.pixelSize:13; font.weight:Font.DemiBold
                                }
                            }
                        }
                        Rectangle {
                            visible:entry.listed; width:28; height:28; radius:14
                            x:8; y:8; color:page.theme.primary
                            Glyph { anchors.centerIn:parent; name:"tag"; color:"white"; size:16 }
                            HoverHandler { id:tagHover }
                            ToolTip.visible:tagHover.hovered; ToolTip.text:qsTr("Listed for sale")
                        }
                        Label {
                            visible:page.tab===1; anchors.left:parent.left; anchors.bottom:parent.bottom
                            anchors.leftMargin:9; anchors.bottomMargin:37
                            width:Math.min(implicitWidth,parent.width-18); elide:Text.ElideRight
                            text:entry.listed ? qsTr("Your listing") : entry.offer?.name || ""
                            color:"white"; font.pixelSize:11; textFormat:Text.PlainText
                            leftPadding:7; rightPadding:7; verticalAlignment:Text.AlignVCenter; height:21
                            background:Rectangle { color:"#b3172133"; radius:10 }
                        }
                        onClicked:{ page.selectCard(modelData,seller,copyIndex); giftDetail.open() }
                        TapHandler {
                            acceptedButtons:Qt.RightButton
                            onTapped:eventPoint=>{
                                page.selectCard(entry.modelData,entry.seller,entry.copyIndex)
                                giftMenu.popup(entry,eventPoint.position.x,eventPoint.position.y)
                            }
                        }
                    }
                }
            }
        }
    }
    AppMenu {
        id:giftMenu; objectName:"giftActions"
        readonly property var best:page.offers.find(o=>o.seller!==Session.userId)
        AppMenuItem { glyph:"gift"; text:qsTr("View gift"); onTriggered:giftDetail.open() }
        AppMenuItem {
            visible:page.tab===1 && !!giftMenu.best; enabled:!Session.accountBusy
            glyph:"coin"; text:qsTr("Buy one · %1 credits").arg(giftMenu.best?.price||0)
            onTriggered:{
                const seller=giftMenu.best
                if (seller) page.ask({op:"BUY",item:page.item.id,quantity:1,seller:seller.seller,price:seller.price},
                    qsTr("Buy %1 from %2 for %3 credits?").arg(page.item.title).arg(seller.name).arg(seller.price))
            }
        }
        AppMenuItem {
            visible:page.item.owned>0; glyph:"tag"
            text:page.item.listed ? qsTr("Edit or remove listing") : qsTr("Sell on marketplace")
            onTriggered:listing.open()
        }
    }
    AppDialog {
        id:giftDetail; objectName:"giftDetails"
        parent:Overlay.overlay; anchors.centerIn:parent; modal:true
        width:Math.min(490,parent.width-40); height:Math.min(parent.height-38,page.tab===2 ? 520 : 390+Math.min(3,page.offers.length)*64+(page.item.owned?52:0))
        padding:18; background:PanelSurface {}
        contentItem:ColumnLayout {
                spacing:10
                RowLayout {
                    Heading { Layout.fillWidth:true; text:page.item.title||""; textFormat:Text.PlainText; elide:Text.ElideRight }
                    ActionButton { glyph:"close"; kind:"quiet"; hint:qsTr("Close"); onClicked:giftDetail.close() }
                }
                Rectangle {
                    Layout.fillWidth:true; Layout.preferredHeight:Math.max(96,Math.min(page.height*0.34,235,page.height-430))
                    color:page.theme.rail; radius:12
                    Loader {
                        id:preview
                        anchors.fill:parent; anchors.margins:6
                        active:giftDetail.visible && !!page.item.asset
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
                ActionButton {
                    objectName:"listGift"; Layout.fillWidth:true; visible:page.item.owned>0
                    kind:"primary"; glyph:"coin"; enabled:!Session.accountBusy
                    text:page.item.listed ? qsTr("Edit listing · %1 credits each").arg(page.item.price) : qsTr("Sell on marketplace")
                    onClicked:listing.open()
                }
                Note { text:qsTr("Edition of %1").arg(page.item.supply||0) }
                ListView {
                    visible:page.tab===1
                    Layout.fillWidth:true; Layout.fillHeight:true; clip:true
                    model:page.offers; spacing:6
                    ScrollBar.vertical:ChatScrollBar {}
                    delegate:RowLayout {
                        id:offer
                        required property var modelData
                        width:ListView.view.width-10; height:58
                        ColumnLayout {
                            Label { Layout.fillWidth:true; text:offer.modelData.name; textFormat:Text.PlainText; elide:Text.ElideRight; font.bold:true }
                            RowLayout {
                                Coin { size:17 }
                                Label {
                                    visible:!!page.item.original_price && page.item.original_price!==offer.modelData.price
                                    text:String(page.item.original_price || ""); font.strikeout:true; color:page.theme.textMuted
                                }
                                Label { text:String(offer.modelData.price); color:page.theme.accent; font.bold:true }
                                Note { text:qsTr("%1 left").arg(offer.modelData.listed) }
                            }
                        }
                        Field {
                            id:qty; objectName:"buyQty-"+offer.modelData.seller; text:"1"; Layout.preferredWidth:70; implicitHeight:38
                            validator:IntValidator { bottom:1; top:offer.modelData.listed }
                            visible:offer.modelData.seller!==Session.userId
                        }
                        ActionButton {
                            objectName:"buyGift-"+offer.modelData.seller; kind:"primary"; text:offer.modelData.seller===Session.userId ? qsTr("Edit") : qsTr("Buy")
                            enabled:!Session.accountBusy && (offer.modelData.seller===Session.userId || qty.acceptableInput)
                            onClicked:offer.modelData.seller===Session.userId ? listing.open() : page.ask({op:"BUY",item:page.item.id,quantity:Number(qty.text),seller:offer.modelData.seller,price:offer.modelData.price},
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
                        ScrollBar.vertical:ChatScrollBar {}
                        delegate:Label {
                            required property var modelData
                            width:ListView.view.width-8; wrapMode:Text.Wrap; textFormat:Text.PlainText
                            color:page.theme.textMuted; font.pixelSize:13
                            text:qsTr("%1 from %2 · %3").arg(modelData.quantity).arg(modelData.sender).arg(Qt.formatDateTime(new Date(Number(modelData.received_ms)),"d MMM yyyy, hh:mm"))
                        }
                    }
                    Note {
                        text:page.item.listed ? qsTr("Anyone can buy listed copies. Credits go directly to your wallet.") : qsTr("Set a price and choose how many copies to sell. You keep all unlisted copies.")
                    }
                    Item { Layout.fillHeight:true }
                }
        }
    }
    AppDialog {
        id:listing
        property var gift: ({})
        parent:Overlay.overlay; anchors.centerIn:parent; implicitWidth:410
        title:gift.listed ? qsTr("Edit marketplace listing") : qsTr("Sell on marketplace")
        onAboutToShow: {
            gift=page.item
            copies.text=String(gift.listed || 1)
            asking.text=String(gift.price || gift.original_price || 1)
        }
        contentItem:ColumnLayout {
            spacing:12
            Heading { text:listing.gift.title||""; textFormat:Text.PlainText; elide:Text.ElideRight }
            Note { text:qsTr("%1 owned · Original price %2 credits").arg(listing.gift.owned||0).arg(listing.gift.original_price||"—") }
            RowLayout {
                ColumnLayout {
                    Layout.fillWidth:true
                    Label { text:qsTr("Copies for sale") }
                    Field {
                        id:copies; objectName:"listQuantity"; Layout.fillWidth:true
                        validator:IntValidator { bottom:1; top:listing.gift.owned||1 }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth:true
                    RowLayout { Coin { size:17 } Label { text:qsTr("Credits per copy") } }
                    Field {
                        id:asking; objectName:"listPrice"; Layout.fillWidth:true
                        validator:IntValidator { bottom:1; top:1000000000 }
                    }
                }
            }
            RowLayout {
                ActionButton {
                    visible:!!listing.gift.listed
                    text:qsTr("Unlist"); enabled:!Session.accountBusy
                    onClicked: {
                        Session.accountAction({op:"LIST",item:listing.gift.id,quantity:0,price:listing.gift.price})
                        listing.close()
                    }
                }
                Item { Layout.fillWidth:true }
                ActionButton { text:qsTr("Cancel"); kind:"quiet"; onClicked:listing.close() }
                ActionButton {
                    objectName:"saveListing"; kind:"primary"; text:qsTr("List for sale")
                    enabled:!Session.accountBusy && copies.acceptableInput && asking.acceptableInput && Number(copies.text)>0 && Number(asking.text)>0
                    onClicked: {
                        Session.accountAction({op:"LIST",item:listing.gift.id,quantity:Number(copies.text),price:Number(asking.text)})
                        listing.close()
                    }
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
            ScrollBar.vertical:ChatScrollBar {}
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
