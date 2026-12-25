import QtQuick
import QtQuick.Controls
import QtMeet
import "../theme"

Popup {
    id: menu
    objectName: "messageActions"
    default property alias items: commands.data
    required property bool canReact
    required property string current
    signal picked(string symbol)
    readonly property Theme theme: Theme {}
    readonly property var quick: ["❤️","👍","😁","👎","😢","💩","🔥","😂","👏","😮","🥰","🙏","🎉","🤔","🤯","🤩","🙌","😎"]
    property var recent: []
    property bool expanded: false
    property point origin
    property bool above: false
    readonly property real stripHeight: canReact ? 50 : 0
    readonly property real normalHeight: stripHeight + commands.implicitHeight + 10
    readonly property real maxHeight: Math.max(0,(parent?.height || 0)-24)
    parent: Overlay.overlay
    popupType: Popup.Item
    margins: 10
    padding: 0
    focus: true
    modal: false
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    width: Math.min(canReact ? 242 : 182, Math.max(0,(parent?.width || 0)-24))
    height: Math.min(maxHeight, expanded ? 344 : normalHeight)
    x: Math.round(Math.max(12,Math.min(origin.x-(canReact ? 30 : 0),(parent?.width || 0)-width-12)))
    y: Math.round(Math.max(12,Math.min(above ? origin.y-height : origin.y,(parent?.height || 0)-height-12)))
    Behavior on height { enabled: menu.opened; NumberAnimation { duration: 185; easing.type: Easing.OutCubic } }
    background: null
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 90 } }
    // Release the overlay immediately so another click can open the new reaction chip.
    exit: null
    Connections {
        target: Session
        function onSessionChanged() { menu.recent=[]; menu.close() }
    }
    function showAt(source, x, y) {
        expanded=false
        origin=source.mapToItem(parent,x,y)
        // Use the full menu footprint before the first layout pass, so the
        // strip opens above the cursor when the message is near the bottom.
        above=origin.y+stripHeight+commands.children.length*34+22>parent.height && origin.y>parent.height/2
        rail.resetScroll()
        open()
        content.forceActiveFocus()
        if (canReact) {
            for (let i=0; i<6; ++i) faces.itemAt(i)?.animateIn()
        }
    }
    function choose(symbol) {
        if (!symbol || !canReact) return
        const remember=symbol!==current
        close()
        if (remember) recent=[symbol].concat(recent.filter(s=>s!==symbol)).slice(0,21)
        picked(symbol)
    }
    function toggle() {
        expanded=!expanded
        if (expanded) browser.item?.forceActiveFocus()
        else content.forceActiveFocus()
    }
    contentItem: FocusScope {
        id: content
        focus: true
        Keys.onPressed: event => {
            if (menu.expanded) {
                if (event.key===Qt.Key_Escape) { menu.toggle(); event.accepted=true }
                return
            }
            const rows=commands.children
            if (event.key===Qt.Key_Down || event.key===Qt.Key_Up) {
                const step=event.key===Qt.Key_Down ? 1 : -1
                let at=step>0 ? -1 : 0
                for (let i=0;i<rows.length;i++) if (rows[i].activeFocus) at=i
                for (let n=0;n<rows.length;n++) {
                    at=(at+step+rows.length)%rows.length
                    if (rows[at].visible && rows[at].enabled) { rows[at].forceActiveFocus(Qt.TabFocusReason); break }
                }
                event.accepted=true
            } else if (menu.canReact && (event.key===Qt.Key_Left || event.key===Qt.Key_Right)) {
                let at=-1
                for (let i=0;i<faces.count;i++) if (faces.itemAt(i).activeFocus) at=i
                const next=faces.itemAt(at<0 ? 0 : (at+(event.key===Qt.Key_Left ? -1 : 1)+faces.count)%faces.count)
                next.forceActiveFocus(Qt.TabFocusReason)
                event.accepted=true
            } else if (menu.canReact && (event.matches(StandardKey.Find) ||
                       (event.text && event.text.trim().length && !(event.modifiers & (Qt.ControlModifier|Qt.AltModifier))))) {
                menu.toggle()
                browser.item.startSearch(event.matches(StandardKey.Find) ? "" : event.text)
                event.accepted=true
            }
        }
        PanelSurface {
            id: actionCard
            visible: !menu.expanded
            y: menu.stripHeight
            width: Math.min(182,parent.width)
            height: Math.max(0,Math.min(menu.normalHeight,parent.height)-y)
            anchors.horizontalCenter: parent.horizontalCenter
            radius: 11
            Flickable {
                anchors.fill: parent
                anchors.margins: 5
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                contentHeight: commands.implicitHeight
                Column { id: commands; width: parent.width }
            }
        }
        PanelSurface {
            visible: menu.canReact
            width: parent.width
            height: menu.expanded ? parent.height : 42
            radius: menu.expanded ? 14 : 21
            Behavior on radius { NumberAnimation { duration: 150 } }
            Rectangle {
                visible: !menu.expanded
                width: 11; height: 11; radius: 6
                x: parent.width-38; y: 38
                color: menu.theme.surface
                Rectangle { x: 11; y: 10; width: 6; height: 6; radius: 3; color: menu.theme.surface }
            }
            ReactionStrip {
                id: rail
                contentWidth: faces.count*width/6
                objectName: "quickReactions"
                visible: !menu.expanded
                x: 7; y: 1
                width: parent.width-44; height: 40
                Row {
                    y: 4
                    Repeater {
                        id: faces
                        model: !menu.canReact ? [] : menu.current && !menu.quick.slice(0,6).includes(menu.current)
                               ? [menu.current].concat(menu.quick.filter(symbol=>symbol!==menu.current)) : menu.quick
                        delegate: ReactionButton {
                            id: face
                            quick: true
                            width: rail.width/6; height: 32
                            highlight: menu.theme.accentSoft
                            selected: menu.current===symbol
                            onActiveFocusChanged: if (activeFocus) rail.reveal(face)
                            onClicked: menu.choose(symbol)
                        }
                    }
                }
            }
            Loader {
                id: browser
                anchors.fill: parent
                active: menu.expanded && menu.visible
                sourceComponent: ReactionBrowser {
                    current: menu.current
                    favorites: menu.recent.concat(menu.quick)
                    onPicked: symbol => menu.choose(symbol)
                    onBack: menu.toggle()
                }
            }
            AbstractButton {
                id: expand
                objectName: "expandReactions"
                width: 34; height: 36
                anchors.right: parent.right
                anchors.rightMargin: 4
                y: 3
                hoverEnabled: true
                Accessible.name: menu.expanded ? qsTr("Back to message actions") : qsTr("More reactions")
                ToolTip.text: Accessible.name
                ToolTip.visible: hovered && !down
                ToolTip.delay: 650
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                contentItem: Item {
                    Rectangle {
                        anchors.centerIn: parent
                        width: 24; height: 24; radius: 12
                        color: expand.hovered || expand.visualFocus ? menu.theme.surfaceHover : menu.theme.surfaceAlt
                        Glyph {
                            anchors.centerIn: parent
                            size: 17
                            color: menu.theme.textMuted
                            name: "chevron"
                            rotation: menu.expanded ? 180 : 0
                            Behavior on rotation { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                        }
                    }
                }
                onClicked: menu.toggle()
            }
        }
    }
}
