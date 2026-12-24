import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtMeet
import "../theme"

Popup {
    id: picker
    objectName: "giftPicker"
    readonly property Theme theme: Theme {}
    property var peer: 0
    property string person
    property var selected: 0
    property bool sending: false
    property string status
    readonly property var gifts: (Session.account.items || []).filter(g=>g.owned>0)
    readonly property var gift: gifts.find(g=>g.id===selected)
    function openFor(id,name) {
        peer=id; person=name; selected=0; status=""; quantity.text="1"
        open()
        Session.accountAction({op:"STATUS"})
    }
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width-30,510); height: Math.min(parent.height-30,510)
    padding: 20
    modal: true
    background: PanelSurface {}
    Connections {
        target: Session
        function onAccountResult(message,error) {
            if (picker.sending) {
                picker.sending=false
                picker.status=message
                if (!error) picker.selected=0
            }
        }
    }
    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Label { text: qsTr("Gift to %1").arg(picker.person); font.pixelSize: 20; font.bold: true; textFormat: Text.PlainText; Layout.fillWidth: true; elide: Text.ElideRight }
            ActionButton { glyph:"close"; kind:"quiet"; hint:qsTr("Close"); onClicked:picker.close() }
        }
        Label { text: qsTr("Your collection  ·  Only unlisted copies can be sent."); color: picker.theme.textMuted; Layout.fillWidth:true; wrapMode: Text.Wrap }
        GridView {
            id: grid
            Layout.fillWidth:true; Layout.fillHeight:true
            clip:true; cellWidth:Math.floor(width/3); cellHeight:146
            model: picker.gifts
            delegate: ItemDelegate {
                id: card
                objectName:"giftCopy-"+modelData.id
                required property var modelData
                width: grid.cellWidth-6; height: grid.cellHeight-6
                enabled: modelData.owned>modelData.listed
                opacity: enabled ? 1 : 0.5
                onClicked: { picker.selected=modelData.id; quantity.text="1"; picker.status="" }
                background: Rectangle {
                    radius: 12; color: card.hovered ? picker.theme.accentSoft : picker.theme.surfaceAlt
                    border.width: 2; border.color: picker.selected===card.modelData.id ? picker.theme.accent : "transparent"
                }
                contentItem: ColumnLayout {
                    GiftArt {
                        visible:card.modelData.media!=="video"
                        media:card.modelData.media
                        sourceUrl:visible ? Session.collectibleUrl(card.modelData.asset) : ""
                        Layout.fillWidth:true; Layout.fillHeight:true
                        resolution:200; animate:card.hovered
                    }
                    Glyph { visible:card.modelData.media==="video"; name:"video"; color:picker.theme.accent; size:36; Layout.alignment:Qt.AlignHCenter }
                    Label { text:card.modelData.title; textFormat:Text.PlainText; Layout.fillWidth:true; elide:Text.ElideRight; horizontalAlignment:Text.AlignHCenter }
                    Label { text:qsTr("%1 of %2 available").arg(card.modelData.owned-card.modelData.listed).arg(card.modelData.owned); font.pixelSize:11; color:picker.theme.textMuted; Layout.alignment:Qt.AlignHCenter }
                }
            }
            Label { anchors.centerIn:parent; visible:!grid.count; text:qsTr("Buy your first gift in Wallet → NFT market.") }
        }
        Label { visible:!!text; text:picker.status; Layout.fillWidth:true; color:picker.theme.accent; wrapMode: Text.Wrap; textFormat:Text.PlainText }
        RowLayout {
            visible:!!picker.gift
            Label { text:qsTr("Copies") }
            Field { id:quantity; Layout.preferredWidth:76; validator:IntValidator { bottom:1; top:picker.gift ? picker.gift.owned-picker.gift.listed : 1 } }
            Item { Layout.fillWidth:true }
            ActionButton {
                objectName:"confirmGift"
                text:qsTr("Send gift"); glyph:"gift"; kind:"primary"
                enabled:quantity.acceptableInput && !Session.accountBusy && !picker.sending
                onClicked: {
                    picker.sending=true
                    Session.accountAction({op:"GIFT",item:picker.selected,quantity:Number(quantity.text),recipient:picker.peer})
                }
            }
        }
    }
}
