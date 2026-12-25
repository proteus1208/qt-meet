import QtQuick
import QtQuick.Controls
import "../theme"

MouseArea {
    id:autoScroll
    required property Flickable view
    parent:view
    anchors.fill:parent
    z:scrolling ? 1000 : 15
    preventStealing:true
    acceptedButtons:Qt.MiddleButton
    hoverEnabled:latched
    property bool latched:false
    property bool holding:false
    property bool moved:false
    property real centerY
    property real centerX
    readonly property Theme theme:Theme {}
    signal started()
    readonly property bool scrolling:latched || holding
    cursorShape:scrolling ? Qt.SizeVerCursor : Qt.ArrowCursor
    onPressed:event=>{
        if (scrolling) { stop(); event.accepted=true; return }
        view.cancelFlick()
        started()
        centerX=event.x; centerY=event.y
        holding=true; moved=false
    }
    onPositionChanged:if (holding && Math.abs(mouseY-centerY)>5) moved=true
    onReleased:event=>{
        if (holding && !moved && Math.abs(event.y-centerY)<6) latched=true
        holding=false
    }
    function stop(){ latched=false; holding=false; view.cancelFlick() }
    onVisibleChanged:if (!visible) stop()
    onCanceled:stop()
    onExited:if (latched) stop()
    // A selectable message or an overlay can take the left press before
    // the flickable sees it. Consume the stop click above the view instead.
    MouseArea {
        parent: autoScroll.view.Window.window?.contentItem ?? null
        anchors.fill: parent
        z: 10000
        enabled: autoScroll.latched || pressed
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        preventStealing: true
        onPressed: event => autoScroll.stop()
    }
    Shortcut { sequence:"Escape"; enabled:autoScroll.scrolling; onActivated:autoScroll.stop() }
    Timer {
        interval:16; repeat:true; running:autoScroll.scrolling && autoScroll.visible
        onTriggered:{
            const v=autoScroll.view, diff=autoScroll.mouseY-autoScroll.centerY
            if(Math.abs(diff)<=6) return
            const step=Math.sign(diff)*Math.min(55,Math.pow((Math.abs(diff)-6)/13,1.3))
            v.contentY=Math.max(v.originY-v.topMargin,Math.min(v.originY+v.contentHeight-v.height+v.bottomMargin,v.contentY+step))
        }
    }
    Rectangle {
        visible:autoScroll.scrolling; x:autoScroll.centerX-14; y:autoScroll.centerY-14
        width:28; height:28; radius:14; color:autoScroll.theme.surface; border.color:autoScroll.theme.accent
        Glyph { anchors.centerIn:parent; name:"transfer"; size:16; color:autoScroll.theme.accent }
    }
}
