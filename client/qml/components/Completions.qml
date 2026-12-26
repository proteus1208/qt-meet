import QtQuick
import QtQuick.Controls
import QtMeet
import "../theme"
import "Emoji.js" as Emoji

PanelSurface {
    id: box
    required property var editor
    property bool allowPeople: true
    property var catalog: []
    readonly property Theme theme: Theme {}
    property string token: ""
    property int begin: 0
    property bool ready: false
    readonly property bool people: token.startsWith("@")
    objectName: "completions"
    visible: !!token && editor.activeFocus && options.count > 0
    height: (people ? Math.min(5, options.count) : 1) * 42 + 12
    radius: theme.radius
    color: theme.surface
    border.color: theme.border
    z: 4
    function update() {
        const prefix = editor.text.slice(0, editor.cursorPosition)
        // A shortcode may touch the preceding word. Keep clock times, URL
        // schemes and the closing colon of a completed code out of suggestions.
        const match = /(:[a-z0-9_+-]{1,72})$/i.exec(prefix)
                   || /(?:^|[^\w.])(@[a-z0-9_-]{0,64})$/i.exec(prefix)
                   || /(?:^|\s)(:)$/.exec(prefix)
        const next = match && !/\d:\d+$/.test(prefix) && !editor.inputMethodComposing
                   && editor.activeFocus && editor.selectionStart===editor.selectionEnd ? match[1] : ""
        if (!allowPeople && next.startsWith("@")) { token=""; return }
        begin = prefix.length - next.length
        if (token === next) return
        ready = false
        token = next
        options.currentIndex = 0
        debounce.stop()
        if (people) debounce.restart()
    }
    function accept(i) {
        const entry = options.model[i]
        if (!entry) return
        const value = people ? "@" + entry.username + " " : entry.split(" ")[0]
        const start = begin
        const end = editor.cursorPosition
        token = ""
        editor.remove(start, end)
        editor.insert(start, value)
        editor.cursorPosition = start + value.length
        token = ""
        editor.forceActiveFocus()
    }
    function key(event) {
        if (!visible || editor.inputMethodComposing) return false
        switch (event.key) {
        case Qt.Key_Escape: token = ""; break
        case Qt.Key_Left: if (people) return false; options.decrementCurrentIndex(); break
        case Qt.Key_Right: if (people) return false; options.incrementCurrentIndex(); break
        case Qt.Key_Up: options.decrementCurrentIndex(); break
        case Qt.Key_Down: options.incrementCurrentIndex(); break
        case Qt.Key_Tab: case Qt.Key_Return: case Qt.Key_Enter:
            if (event.modifiers & Qt.ShiftModifier) return false
            accept(Math.max(0, options.currentIndex)); break
        default: return false
        }
        event.accepted = true
        return true
    }
    Timer {
        id: debounce
        interval: 150
        onTriggered: {
            Chat.findMentions(box.token.slice(1))
            box.ready = true
        }
    }
    ListView {
        id: options
        objectName: "completionOptions"
        anchors.fill: parent
        anchors.margins: 6
        clip: true
        keyNavigationWraps: true
        model: !box.token ? [] : box.people ? (box.ready ? Chat.mentions : [])
             : Emoji.customEntries(box.catalog,box.token.slice(1)).concat(Emoji.search(box.token.slice(1))).slice(0, 120)
        onCountChanged: if (count) currentIndex = 0
        orientation: box.people ? ListView.Vertical : ListView.Horizontal
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ChatScrollBar { policy: box.people ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
        WheelHandler {
            enabled: !box.people
            target: null
            onWheel: event => {
                const delta=event.pixelDelta.y || event.angleDelta.y*0.8
                if (delta) {
                    options.contentX=Math.max(0,Math.min(options.contentWidth-options.width,options.contentX-delta))
                    event.accepted=true
                }
            }
        }
        delegate: ItemDelegate {
            id: choice
            required property int index
            required property var modelData
            width: box.people ? options.width : 43
            height: 42
            focusPolicy: Qt.NoFocus
            readonly property bool person: typeof modelData !== "string"
            text: person ? modelData.name + "   @" + modelData.username : ""
            Accessible.name: person ? text : modelData.slice(modelData.indexOf(" ")+1)
            background: Rectangle {
                radius: box.theme.radiusSm
                color: choice.ListView.isCurrentItem ? box.theme.accentSoft :
                       choice.hovered ? box.theme.surfaceHover : "transparent"
            }
            contentItem: Label {
                leftPadding: choice.person ? 42 : 0
                Avatar {
                    objectName:"mentionAvatar"; userId:seed
                    visible:choice.person
                    anchors.left:parent.left; anchors.verticalCenter:parent.verticalCenter
                    size:30
                    name:choice.person ? choice.modelData.name : ""
                    seed:choice.person ? Number(choice.modelData.id||0) : 0
                }
                Image {
                    width: 26; height: 26
                    anchors.centerIn: parent
                    sourceSize: Qt.size(26, 26)
                    source: choice.person ? "" : Emoji.source(choice.modelData.split(" ")[0],box.catalog)
                }
                text: choice.text
                textFormat: Text.PlainText
                color: box.theme.text
                font.pixelSize: 15
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
            TapHandler {
                enabled: !choice.person
                acceptedButtons: Qt.RightButton
                onTapped: Shell.copyText(Emoji.portable(choice.modelData.split(" ")[0]))
            }
            onClicked: box.accept(index)
        }
    }
}
