import QtQuick
import QtQuick.Controls
import "Emoji.js" as Emoji

AbstractButton {
    id: button
    required property string modelData
    required property int index
    required property color highlight
    property bool quick: false
    property bool selected: false
    readonly property string symbol: modelData.split(" ",1)[0]
    objectName: (quick ? "quickReaction-" : "reaction-") + symbol
    text: symbol
    padding: 0
    hoverEnabled: true
    focusPolicy: quick ? Qt.TabFocus : Qt.NoFocus
    Accessible.name: Emoji.names.get(symbol) || symbol
    ToolTip.text: Accessible.name
    ToolTip.visible: hovered && !down
    ToolTip.delay: 700
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    background: Rectangle {
        radius: button.quick ? width/2 : 8
        color: button.highlight
        opacity: button.selected || button.visualFocus || button.highlightedByKey ? 1 : button.hovered ? 0.56 : 0
        Behavior on opacity { NumberAnimation { duration: 100 } }
    }
    property bool highlightedByKey: false
    contentItem: Item {
        Image {
            id: icon
            sourceSize: Qt.size(width, width)
            source: Emoji.symbols.get(button.symbol) || ""
            width: button.quick ? 22 : 21
            height: width
            anchors.centerIn: parent
            smooth: true
            property real entry: 1
            property real lift: 0
            property real emphasis: button.down ? 0.84 : button.hovered || button.visualFocus ? 1.16 : 1
            Behavior on emphasis { NumberAnimation { duration: 125; easing.type: Easing.OutCubic } }
            scale: entry * emphasis * (1 + lift * (button.symbol==="❤️" ? 0.18 : 0.065))
            anchors.verticalCenterOffset: (1-entry)*7 + (button.symbol==="👎" ? 2 : -2)*lift
            rotation: (button.symbol==="❤️" ? 0 : button.index%2 ? -13 : 13)*lift
            SequentialAnimation {
                id: arrival
                PauseAnimation { duration: Math.min(5,button.index)*23 }
                NumberAnimation { target: icon; property: "entry"; from: 0.25; to: 1; duration: 260; easing.type: Easing.OutBack }
            }
            SequentialAnimation {
                id: wave
                NumberAnimation { target: icon; property: "lift"; to: 1; duration: 130; easing.type: Easing.OutQuad }
                NumberAnimation { target: icon; property: "lift"; to: -0.45; duration: 155; easing.type: Easing.InOutQuad }
                NumberAnimation { target: icon; property: "lift"; to: 0; duration: 180; easing.type: Easing.OutBack }
            }
        }
    }
    function animateIn() {
        icon.entry=0.25
        arrival.restart()
    }
    onHoveredChanged: if (hovered) wave.restart()
    onVisualFocusChanged: if (visualFocus) wave.restart()
    GridView.onPooled: { wave.stop(); icon.lift=0 }
}
