import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "../theme"

Popup {
    id: card
    objectName: "personProfile"
    property double peer: Chat.activePeerId
    property string displayName: Chat.activePeerName
    property int status: Chat.activePeerPresence
    signal messageRequested()
    signal editRequested()
    signal giftRequested()
    signal creditRequested()
    readonly property Theme theme: Theme {}
    readonly property var contact: Chat.contacts[String(card.peer)]
    readonly property bool admin: card.peer === Session.account.adminId
    readonly property bool blocked: Chat.blocked.indexOf(String(card.peer))>=0
    property var awards:[]
    property var level:({})
    onAboutToShow:{
        awards=[]; level={}
        if (peer && !admin && !blocked) Session.requestGifts(peer)
    }
    Connections {
        target:Session
        function onDistinctionsReady(uid,list,rank) {
            if (uid===card.peer && card.visible) { card.awards=list; card.level=rank }
        }
    }
    MemberAwards { id:awardSheet; entries:card.awards }
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(390,parent.width-30)
    modal: true
    padding: 20
    background: PanelSurface {}
    contentItem: ColumnLayout {
        spacing: 12
        Item {
            Layout.fillWidth: true
            implicitHeight: Math.max(86, portrait.size + portrait.frameTop + portrait.frameBottom)
            Avatar {
                id: portrait
                anchors.centerIn: parent
                anchors.verticalCenterOffset: (frameTop - frameBottom) / 2
                name: card.displayName; userId:card.peer; seed: card.peer; size: 82
            }
            ActionButton { anchors.right: parent.right; glyph: "close"; kind: "quiet"; hint: qsTr("Close"); onClicked: card.close() }
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Label { text: card.displayName; font.pixelSize: 22; font.bold: true; Layout.maximumWidth: 270; elide: Text.ElideRight; textFormat: Text.PlainText }
            AccountBadge { userId: card.peer }
        }
        Label {
            Layout.alignment: Qt.AlignHCenter
            text: card.admin ? qsTr("Server administrator") : card.theme.presenceText(card.status,Chat.presenceTimes[String(card.peer)])
            color: card.theme.textMuted
        }
        RowLayout {
            Layout.fillWidth: true
            Repeater {
                model: card.admin ? 1 : 3
                Button {
                    id: quick
                    objectName:card.objectName+"-action-"+index
                    required property int index
                    Layout.fillWidth: true; Layout.preferredWidth: 90; implicitHeight: 70
                    text: [qsTr("Message"),qsTr("Call"),qsTr("Send gift")][index]
                    background: Rectangle { radius: 11; color: quick.hovered ? card.theme.accentSoft : card.theme.surfaceAlt }
                    contentItem: Column {
                        spacing: 6; topPadding: 6
                        Glyph { name: ["chat","phone","gift"][quick.index]; anchors.horizontalCenter: parent.horizontalCenter; size: 22; color: card.theme.accent }
                        Label { text: quick.text; font.pixelSize: 13; anchors.horizontalCenter: parent.horizontalCenter }
                    }
                    onClicked: {
                        card.close()
                        if (index===0) card.messageRequested()
                        if (index===1) Call.callUser(card.peer,card.displayName,false)
                        if (index===2) card.giftRequested()
                    }
                }
            }
        }
        RowLayout {
            visible:!!card.level.number && !card.admin
            Layout.fillWidth:true
            Label { text:qsTr("Level %1").arg(card.level.number||1); color:card.theme.accent; Layout.fillWidth:true; font.bold:true }
            ActionButton { visible:card.awards.length>0; kind:"selected"; glyph:"star"; text:qsTr("%1 badges").arg(card.awards.length); onClicked:awardSheet.open() }
        }
        Rectangle { visible:!card.admin; Layout.fillWidth: true; implicitHeight: 1; color: card.theme.border }
        ActionButton {
            visible: !card.admin
            glyph: "coin"; alignLeft: true; kind: "quiet"; Layout.fillWidth: true
            text: qsTr("Send credits")
            onClicked: { card.close(); card.creditRequested() }
        }
        Label { visible: !!text; text: card.contact?.address || ""; textFormat: Text.PlainText; Layout.fillWidth: true; elide: Text.ElideRight }
        Label { visible: !!text; text: card.contact?.note || ""; textFormat: Text.PlainText; Layout.fillWidth: true; maximumLineCount: 3; wrapMode: Text.Wrap; elide: Text.ElideRight; color: card.theme.textMuted }
        ActionButton {
            visible: !card.admin
            glyph: "user"; alignLeft: true; kind: "quiet"; Layout.fillWidth: true
            text: card.contact ? qsTr("Edit contact") : qsTr("Add to contacts")
            onClicked: { card.close(); card.editRequested() }
        }
        ActionButton {
            visible: !card.admin
            glyph: "block"; ink: card.theme.danger; alignLeft: true; kind: "quiet"; Layout.fillWidth: true
            text: card.blocked ? qsTr("Unblock user") : qsTr("Block user")
            onClicked: { Chat.personal(card.blocked ? "UNBLOCK" : "BLOCK",card.peer); card.close() }
        }
    }
}
