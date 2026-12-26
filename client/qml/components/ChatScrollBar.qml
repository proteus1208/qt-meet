import QtQuick
import QtQuick.Controls
import "../theme"

ScrollBar {
    id: bar
    readonly property Theme theme: Theme {}
    property bool relativeDrag:true
    // An attached ListView places its own bar. A custom ScrollView bar must
    // provide the geometry normally supplied by the platform style.
    readonly property bool inScrollView:parent instanceof ScrollView
    readonly property var viewport:inScrollView ? parent.contentItem : parent
    Binding on x { when:bar.inScrollView; value:bar.inScrollView && !bar.mirrored ? bar.parent.width-bar.width : 0 }
    Binding on y { when:bar.inScrollView; value:bar.inScrollView ? bar.parent.topPadding : 0 }
    Binding on height { when:bar.inScrollView; value:bar.inScrollView ? bar.parent.availableHeight : 0 }
    interactive: true
    hoverEnabled: true
    policy: dragArea.pressed ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
    implicitWidth:18; width:18
    leftPadding:10; rightPadding:0; topPadding:0; bottomPadding:0
    enabled:size<1 || dragArea.pressed
    HoverHandler { cursorShape:Qt.PointingHandCursor }
    minimumSize: height>0 ? Math.min(1,32/height) : 0
    z: 20
    // Keep the full grab target even with a three-pixel thumb.
    onPositionChanged: reveal.restart()
    Timer { id: reveal; interval: 550 }
    // Recalculate the travel ratio for each delta. ListView can change its
    // origin and estimate of the remaining height as delegates are recycled.
    MouseArea {
        id:dragArea
        objectName:"scrollGrab"
        z:4; anchors.fill:parent
        enabled:bar.relativeDrag && bar.orientation===Qt.Vertical
        preventStealing:true
        property real lastY
        function moveBy(delta) {
            const travel=Math.max(1,height*(1-bar.visualSize))
            const target=bar.viewport
            if (target instanceof Flickable) {
                const start=target.originY-target.topMargin
                const range=Math.max(0,target.contentHeight+target.topMargin+target.bottomMargin-target.height)
                target.contentY=Math.max(start,Math.min(start+range,target.contentY+delta*range/travel))
            } else {
                bar.position=Math.max(0,Math.min(1-bar.size,bar.position+delta*(1-bar.size)/travel))
            }
        }
        onPressed:mouse=>{
            if (bar.viewport instanceof Flickable) bar.viewport.cancelFlick()
            lastY=mouse.y
            const top=bar.visualPosition*height, thumb=bar.visualSize*height
            if (lastY<top || lastY>top+thumb) moveBy(lastY-top-thumb/2)
        }
        onPositionChanged:mouse=>{
            if (pressed) { moveBy(mouse.y-lastY); lastY=mouse.y }
        }
        onReleased:reveal.restart()
        onCanceled:reveal.restart()
    }
    readonly property bool held:relativeDrag ? dragArea.pressed : pressed
    background: Item {
        Rectangle {
            anchors.right:parent.right; anchors.rightMargin:0.5
            width: 7; height: parent.height; radius: 3.5
            color: bar.theme.textDim
            opacity: bar.enabled && (bar.hovered || bar.held || reveal.running) ? 0.16 : 0
            Behavior on opacity { NumberAnimation { duration: 120 } }
        }
    }
    contentItem: Item {
        Rectangle {
            objectName: "scrollThumb"
            anchors.horizontalCenter: parent.horizontalCenter
            width: 3; height: parent.height; radius: 1.5
            color: bar.held ? bar.theme.accent : bar.hovered ? bar.theme.text : bar.theme.textDim
            opacity: !bar.enabled ? 0 : bar.held || bar.hovered ? 1 : reveal.running ? 0.84 : 0.48
            Behavior on opacity { NumberAnimation { duration: 120 } }
            Behavior on color { ColorAnimation { duration: 110 } }
        }
    }
}
