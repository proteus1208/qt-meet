import QtQuick
import QtQuick.Controls
import "../theme"
import "Emoji.js" as Emoji

FocusScope {
    id: browser
    objectName: "reactionEmojiPicker"
    required property string current
    required property var favorites
    signal picked(string symbol)
    signal back()
    readonly property Theme theme: Theme {}
    readonly property var categories: ["","😂","👋","🐶","🍔","🚀","🏆","💡","❤️","🚩"]
    readonly property var titles: [qsTr("Recent and popular"),qsTr("Smileys"),qsTr("People and gestures"),
        qsTr("Animals and nature"),qsTr("Food and drink"),qsTr("Travel and places"),
        qsTr("Activities"),qsTr("Objects"),qsTr("Symbols"),qsTr("Flags")]
    readonly property var moods: ["happy","sad","sleep","neutral","thinking","cool","love","laugh","angry","wow","party","cat"]
    readonly property var expressions: [
        "M8 14Q12 20 16 14M9 9v1M15 9v1","M8 17Q12 12 16 17M9 9v1M15 9v1",
        "M6 10h4m4 0h4M10 16h4M13 5h3l-3 3h3","M8 15h8M9 9v1M15 9v1",
        "M7 9l3-1m4 1h3M9 11v.4M15 11v.4M9 16l6-2","M4 9h16M6 9v3h4V9m4 0v3h4V9M10 16q3 1 5-1",
        "M6 9q1-2 2 0q1-2 2 0l-2 2zM14 9q1-2 2 0q1-2 2 0l-2 2zM8 15q4 5 8 0",
        "M7 8l3 2-3 1M17 8l-3 2 3 1M8 14h8q-4 8-8 0z",
        "M6 8l4 2m4 0 4-2M9 12v.1M15 12v.1M9 17q3-3 6 0",
        "M9 8v2M15 8v2M10 16a2 2 0 1 1 4 0a2 2 0 1 1-4 0",
        "M7 10q2-3 4 0m2 0q2-3 4 0M10 15h7m-6-2v4",
        "M8 9v1m8 0V9M5 13h3m8 0h3M8 15q2 3 4 0q2 3 4 0M12 15v-2"
    ]
    property int category: 0
    readonly property string query: search.text.trim().replace(/^:/,"").replace(/:$/,"")
    readonly property var popular: Array.from(new Set(favorites.filter(Emoji.selectable).concat(["👻","🤗","😘","🤡","🥳","🏆","🤝","💯","🚀","⚡","😱","😴","🎁"])))
    function startSearch(term) {
        search.forceActiveFocus()
        search.text=term
        search.cursorPosition=term.length
    }
    function selectCategory(i) {
        category=i
        search.clear()
        browser.forceActiveFocus()
        grid.positionViewAtBeginning()
    }
    function pickIndex(i) {
        if (i>=0 && i<grid.count) picked(grid.model[i].split(" ",1)[0])
    }
    Keys.onPressed: event => {
        if (event.key===Qt.Key_Escape) {
            if (search.text || search.activeFocus) selectCategory(category)
            else back()
        } else if (event.matches(StandardKey.Find)) startSearch("")
        else if (event.key===Qt.Key_Down) grid.forceActiveFocus(Qt.TabFocusReason)
        else if (!search.activeFocus && event.text && event.text.trim().length &&
                 !(event.modifiers & (Qt.ControlModifier|Qt.AltModifier))) startSearch(event.text)
        else return
        event.accepted=true
    }
    ReactionStrip {
        id: tabs
        contentWidth: browser.categories.length*32
        objectName: "reactionCategories"
        x: 6; y: 3
        width: parent.width-44; height: 36
        Row {
            y: 2
            Repeater {
                model: browser.categories
                delegate: AbstractButton {
                    id: tab
                    required property int index
                    required property string modelData
                    objectName: "reactionTab-"+index
                    hoverEnabled: true
                    width: 32; height: 32
                    Accessible.name: browser.titles[index]
                    ToolTip.text: Accessible.name
                    ToolTip.visible: hovered && !down
                    ToolTip.delay: 600
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    background: Rectangle {
                        radius: 10
                        color: tab.hovered || tab.visualFocus ? browser.theme.surfaceHover :
                               !browser.query && browser.category===tab.index ? browser.theme.surfaceAlt : "transparent"
                    }
                    contentItem: Item {
                        Glyph { visible: tab.index===0; anchors.centerIn: parent; size: 18; name: "clock"; color: browser.theme.textMuted }
                        Image {
                            anchors.centerIn: parent; width: 20; height: width
                            sourceSize: Qt.size(20, 20)
                            source: Emoji.symbols.get(tab.modelData) || ""
                            scale: tab.hovered ? 1.16 : 1
                            Behavior on scale { NumberAnimation { duration: 125 } }
                        }
                    }
                    onActiveFocusChanged: if (activeFocus) tabs.reveal(tab)
                    onClicked: { tabs.reveal(tab); browser.selectCategory(index) }
                }
            }
        }
    }
    Rectangle { x: 1; y: 41; width: parent.width-2; height: 1; color: browser.theme.border; opacity: 0.65 }
    TextField {
        id: search
        ContextMenu.menu: EditMenu { editor:search }
        objectName: "reactionSearch"
        x: 8; y: 49; width: parent.width-16; height: 34
        leftPadding: 35; rightPadding: 30; topPadding: 0; bottomPadding: 0
        placeholderText: activeFocus ? qsTr("Search") : ""
        Accessible.name: qsTr("Search reactions")
        font.pixelSize: 14
        color: browser.theme.text
        placeholderTextColor: browser.theme.textDim
        selectionColor: browser.theme.primary
        selectedTextColor: "white"
        selectByMouse: true
        maximumLength: 96
        background: Rectangle {
            color: browser.theme.dark ? browser.theme.surfaceAlt : "#f0f1f3"
            radius: 17
            border.color: search.activeFocus ? browser.theme.accent : "transparent"
            Glyph { x: 10; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 16; color: browser.theme.textDim }
        }
        onAccepted: browser.pickIndex(0)
        Keys.onDownPressed: if (grid.count) grid.forceActiveFocus(Qt.TabFocusReason)
        WheelHandler {
            target: null
            onWheel: event => {
                const delta=event.pixelDelta.y || event.angleDelta.y*0.55
                if (!delta) return
                event.accepted=true
                if (shortcuts.visible) shortcuts.scrollBy(-delta)
                else grid.scrollBy(-delta)
            }
        }
        AbstractButton {
            objectName: "clearReactionSearch"
            width: 30; height: parent.height
            anchors.right: parent.right
            visible: !!search.text
            Accessible.name: qsTr("Clear search")
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            contentItem: Item { Glyph { anchors.centerIn: parent; name:"close"; size:15; color:browser.theme.textMuted } }
            onClicked: browser.startSearch("")
        }
    }
    ReactionStrip {
        id: shortcuts
        contentWidth: browser.moods.length*31
        objectName: "reactionShortcuts"
        x: search.x+34; y: search.y; height: search.height; width: search.width-44
        visible: !search.activeFocus && !search.text
        Row {
            Repeater {
                model: browser.moods
                delegate: AbstractButton {
                    id: mood
                    required property int index
                    required property string modelData
                    objectName: "reactionMood-"+modelData
                    hoverEnabled: true
                    width: 31; height: 34
                    Accessible.name: modelData
                    ToolTip.text: modelData
                    ToolTip.visible: hovered && !down
                    ToolTip.delay: 550
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    contentItem: Item {
                        Image {
                            anchors.centerIn: parent; width: 19; height: 19
                            sourceSize: Qt.size(38,38)
                            source: "data:image/svg+xml," + encodeURIComponent(
                                "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' width='24' height='24'>" +
                                "<path fill='none' stroke='" + String(mood.hovered || mood.visualFocus ? browser.theme.accent : browser.theme.textDim) +
                                "' stroke-width='1.65' stroke-linecap='round' stroke-linejoin='round' d='M22 12A10 10 0 1 1 2 12A10 10 0 1 1 22 12"+
                                browser.expressions[mood.index]+"'/></svg>")
                            opacity: mood.hovered || mood.visualFocus ? 1 : 0.81
                            scale: mood.hovered ? 1.13 : 1
                            Behavior on scale { NumberAnimation { duration: 110 } }
                        }
                    }
                    onActiveFocusChanged: if (activeFocus) shortcuts.reveal(mood)
                    onClicked: browser.startSearch(modelData)
                }
            }
        }
    }
    GridView {
        id: grid
        objectName: "reactionGrid"
        x: 5; y: 89
        width: parent.width-8
        height: Math.max(0,parent.height-y-6)
        cellWidth: Math.floor((width-3)/7)
        cellHeight: 33
        reuseItems: true
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: browser.query ? Emoji.search(browser.query) : browser.category ? Emoji.groups[browser.category-1] :
               browser.popular.concat(Emoji.entries.filter(s=>!browser.popular.includes(s.split(" ",1)[0])))
        onModelChanged: { glide.stop(); currentIndex=0; positionViewAtBeginning() }
        keyNavigationEnabled: true
        Keys.onReturnPressed: browser.pickIndex(currentIndex)
        Keys.onEnterPressed: browser.pickIndex(currentIndex)
        Keys.onUpPressed: event => {
            if (currentIndex<7) search.forceActiveFocus()
            else event.accepted=false
        }
        function scrollBy(delta) {
            const start=glide.running ? glide.to : contentY
            glide.stop()
            glide.to=Math.max(originY,Math.min(originY+contentHeight-height,start+delta))
            glide.start()
        }
        onMovementStarted: glide.stop()
        NumberAnimation { id: glide; target: grid; property: "contentY"; duration: 155; easing.type: Easing.OutCubic }
        ScrollBar.vertical: ChatScrollBar { policy: grid.contentHeight>grid.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
        Label {
            anchors.centerIn: parent
            visible: !grid.count
            text: qsTr("No matching emoji")
            font.pixelSize: 13
            color: browser.theme.textDim
        }
        delegate: ReactionButton {
            width: grid.cellWidth; height: grid.cellHeight
            highlight: browser.theme.accentSoft
            selected: browser.current===symbol
            highlightedByKey: grid.activeFocus && GridView.isCurrentItem
            onClicked: browser.picked(symbol)
        }
    }
}
