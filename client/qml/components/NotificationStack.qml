import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "../theme"

Item {
    id: stack
    objectName: "notificationStack"
    required property var host
    signal openChat(double room, double peer, string title)
    property var cards: []
    readonly property int count: cards.length
    readonly property Theme theme: Theme {}
    property var urgent:[]
    function syncImportant() {
        urgent=urgent.filter(c=>Chat.roomUnread(c.room)>0 && Chat.important.includes(c.key))
        if (urgent.length) {
            priority.area=Shell.snapArea(host)
            if (!priority.visible) Shell.showNotification(priority)
        }
        else priority.hide()
    }
    function clear() {
        urgent=[]
        priority.hide()
        const all=cards
        cards=[]
        for (const card of all) card.dismiss(true)
    }
    function push(sender,body,room,peer,title) {
        if (!host || !Session.loggedIn) return
        const key=peer ? "p"+peer : "c"+room
        if (room && Chat.important.includes(key)) {
            urgent=[{room:room,peer:peer,title:title,key:key}].concat(urgent.filter(c=>c.room!==room))
            syncImportant()
            return
        }
        if (!Shell.notificationsEnabled && !Chat.mentioned.includes(String(room))) return
        const area=Shell.snapArea(host)
        if (!area.width) return
        if (cards.length>=3) cards[cards.length-1].dismiss(true)
        const toast=notification.createObject(stack,{sender:sender,body:body.slice(0,200),room:room,peer:peer,titleText:title,area:area})
        if (!toast) return
        cards=[toast].concat(cards)
        Shell.showNotification(toast)
        toast.entered=true
        toast.expire()
    }
    Connections {
        target: Shell
        function onPreferencesChanged() { if (!Shell.notificationsEnabled) stack.clear() }
    }
    Connections {
        target: Session
        function onSessionChanged() { if (!Session.loggedIn) stack.clear() }
    }
    Connections {
        target: Chat
        function onUnreadChanged() { if (stack.urgent.length) stack.syncImportant() }
        function onPersonalChanged() { if (stack.urgent.length) stack.syncImportant() }
        function onVisibleThreadChanged() {
            if (!Chat.visibleThread) return
            for (const card of stack.cards.slice()) {
                if ((card.room && Chat.activeConversationId===card.room) ||
                    (card.peer && Chat.activePeerId===card.peer)) card.dismiss(false)
            }
        }
    }
    Window {
        id:priority
        objectName:"importantNotification"
        flags:Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus | Qt.NoDropShadowWindowHint
        transientParent:null
        color:"transparent"; width:100; height:100
        property rect area:Qt.rect(0,0,0,0)
        x:area.x+area.width-width-10; y:area.y+8
        property var clicked:null
        Item {
            id:urgentBody; anchors.fill:parent
            Repeater {
                model:2
                Rectangle {
                    required property int index
                    anchors.centerIn:parent; width:62; height:62; radius:31; color:"#ff354b"
                    SequentialAnimation on scale {
                        running:priority.visible; loops:Animation.Infinite
                        PauseAnimation { duration:index*550 }
                        NumberAnimation { from:1; to:1.57; duration:1100 }
                        PauseAnimation { duration:(1-index)*550 }
                    }
                    opacity:Math.max(0,(1.57-scale)*0.65)
                }
            }
            Rectangle {
                anchors.centerIn:parent; width:60; height:60; radius:30; color:"#df2849"
                border.color:"#ff94a6"
                Label {
                    anchors.centerIn:parent; color:"white"; font.bold:true; font.pixelSize:22
                    text:{ const count=stack.urgent.reduce((n,c)=>n+Chat.roomUnread(c.room),0); return count>99?"99+":String(count) }
                }
                MouseArea {
                    anchors.fill:parent; cursorShape:Qt.PointingHandCursor
                    onClicked:if (!shrink.running && stack.urgent.length) { priority.clicked=stack.urgent[0]; shrink.start() }
                }
            }
        }
        ParallelAnimation {
            id:shrink
            NumberAnimation { target:urgentBody; property:"scale"; to:0.45; duration:175; easing.type:Easing.InQuad }
            NumberAnimation { target:urgentBody; property:"opacity"; to:0; duration:175 }
            onFinished:{
                const c=priority.clicked
                priority.clicked=null
                priority.hide()
                urgentBody.scale=1; urgentBody.opacity=1
                if (c && Session.loggedIn) {
                    stack.urgent=stack.urgent.filter(x=>x.room!==c.room)
                    stack.openChat(c.room,c.peer,c.title)
                    stack.syncImportant()
                }
            }
        }
    }
    Component {
        id: notification
        Window {
            id: toast
            objectName: "messageNotification"
            required property string sender
            required property string body
            required property double room
            required property double peer
            required property string titleText
            required property rect area
            property bool entered: false
            property bool leaving: false
            readonly property int position: Math.max(0,stack.cards.indexOf(toast))
            transientParent: null
            flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus | Qt.NoDropShadowWindowHint
            color: "transparent"
            width: Math.min(area.width-16,364)
            height: 94
            x: area.x+area.width-width-12
            y: area.y+area.height-12-height*(position+1)
            Behavior on y { enabled: toast.entered && !toast.leaving; NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }
            function expire() { lifetime.restart() }
            function dismiss(immediate) {
                if (leaving) { if (immediate) { exitTimer.stop(); dispose() } return }
                leaving=true
                lifetime.stop()
                if (immediate) dispose()
                else { entered=false; exitTimer.start() }
            }
            function dispose() {
                visible=false
                stack.cards=stack.cards.filter(card=>card!==toast)
                destroy()
            }
            Timer { id: lifetime; interval: 5400; onTriggered: toast.dismiss(false) }
            Timer { id: exitTimer; interval: 160; onTriggered: toast.dispose() }
            Rectangle {
                width: parent.width-6; height: parent.height-8
                x: toast.entered ? 3 : parent.width
                y: 4
                opacity: toast.entered ? 1 : 0
                Behavior on x { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                Behavior on opacity { NumberAnimation { duration: 130 } }
                color: stack.theme.surface
                radius: 15
                border.color: stack.theme.border
                HoverHandler {
                    onHoveredChanged: if (!toast.leaving) { if (hovered) lifetime.stop(); else toast.expire() }
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        stack.openChat(toast.room,toast.peer,toast.titleText)
                        toast.dismiss(false)
                    }
                }
                RowLayout {
                    anchors.fill: parent; anchors.margins: 12
                    spacing: 11
                    Avatar { visible:!Session.locked; size: 42; name: toast.sender; userId:toast.peer; seed: toast.peer || toast.room }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label {
                            Layout.fillWidth: true; font.weight: Font.DemiBold; font.pixelSize: 14
                            elide: Text.ElideRight; textFormat: Text.PlainText; text: Session.locked ? "QtMeet" : toast.sender; color: stack.theme.text
                        }
                        Label {
                            Layout.fillWidth: true; font.pixelSize: 13; maximumLineCount: 2
                            elide: Text.ElideRight; wrapMode: Text.Wrap; textFormat: Text.PlainText
                            text: Session.locked ? qsTr("New message") : (Chat.mentioned.includes(String(toast.room)) ? "@  " : "")+toast.body; color: stack.theme.textMuted
                        }
                    }
                    ActionButton {
                        Layout.alignment: Qt.AlignTop
                        glyph: "close"; implicitHeight: 28; iconSize: 15; kind: "quiet"
                        hint: qsTr("Dismiss"); onClicked: toast.dismiss(false)
                    }
                }
            }
        }
    }
}
