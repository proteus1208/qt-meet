import QtQuick
import QtQuick.Controls
import "../theme"

MouseArea {
    id:mouse
    required property Flickable view
    parent:view
    anchors.fill:parent
    z:15
    preventStealing:true
    acceptedButtons:latched ? Qt.AllButtons : Qt.MiddleButton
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
        if (latched) { stop(); return }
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
    function stop(){ latched=false; holding=false }
    onVisibleChanged:if (!visible) stop()
    onCanceled:stop()
    onExited:if (latched) stop()
    Shortcut { sequence:"Escape"; enabled:mouse.scrolling; onActivated:mouse.stop() }
    Timer {
        interval:16; repeat:true; running:mouse.scrolling && mouse.visible
        onTriggered:{
            const v=mouse.view, diff=mouse.mouseY-mouse.centerY
            if(Math.abs(diff)<=6) return
            const step=Math.sign(diff)*Math.min(55,Math.pow((Math.abs(diff)-6)/13,1.3))
            v.contentY=Math.max(v.originY-v.topMargin,Math.min(v.originY+v.contentHeight-v.height+v.bottomMargin,v.contentY+step))
        }
    }
    Rectangle {
        visible:mouse.scrolling; x:mouse.centerX-14; y:mouse.centerY-14
        width:28; height:28; radius:14; color:mouse.theme.surface; border.color:mouse.theme.accent
        Glyph { anchors.centerIn:parent; name:"transfer"; size:16; color:mouse.theme.accent }
    }
}
