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
    function clear() {
        const all=cards
        cards=[]
        for (const card of all) card.dismiss(true)
    }
    function push(sender,body,room,peer,title) {
        if (!Shell.notificationsEnabled || !host || !Session.loggedIn) return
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
        function onVisibleThreadChanged() {
            if (!Chat.visibleThread) return
            for (const card of stack.cards.slice()) {
                if ((card.room && Chat.activeConversationId===card.room) ||
                    (card.peer && Chat.activePeerId===card.peer)) card.dismiss(false)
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
                    Avatar { size: 42; name: toast.sender; userId:toast.peer; seed: toast.peer || toast.room }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 4
                        Label {
                            Layout.fillWidth: true; font.weight: Font.DemiBold; font.pixelSize: 14
                            elide: Text.ElideRight; textFormat: Text.PlainText; text: toast.sender; color: stack.theme.text
                        }
                        Label {
                            Layout.fillWidth: true; font.pixelSize: 13; maximumLineCount: 2
                            elide: Text.ElideRight; wrapMode: Text.Wrap; textFormat: Text.PlainText
                            text: toast.body; color: stack.theme.textMuted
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
