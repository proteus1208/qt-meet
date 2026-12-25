import QtQuick
import QtQuick.Controls
import "../theme"

MouseArea {
    id: grip
    required property ListView view
    required property int pinIndex
    required property int count
    required property real stride
    required property string title
    property string icon: "pin"
    signal dropped(int from,int to)
    readonly property Theme theme: Theme {}
    implicitWidth: 28; implicitHeight: 30
    hoverEnabled: true
    preventStealing: true
    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
    ToolTip.visible: containsMouse && !pressed
    ToolTip.delay: 550
    ToolTip.text: qsTr("Drag to reorder pins")
    property int destination: -1
    property real pointerY: 0
    property real firstY: 0
    property bool moving: false
    function trackPointer(px,py) {
        pointerY=mapToItem(view,px,py).y
        if (Math.abs(pointerY-firstY)>5) moving=true
        destination=Math.max(0,Math.min(count-1,Math.floor((pointerY+view.contentY-view.originY)/stride)))
    }
    onPressed: mouse=>{
        firstY=mapToItem(view,mouse.x,mouse.y).y
        destination=pinIndex
    }
    onPositionChanged: mouse=>{ if (grip.pressed) trackPointer(mouse.x,mouse.y) }
    onCanceled: moving=false
    onReleased: mouse=>{
        trackPointer(mouse.x,mouse.y)
        const commit=moving && destination!==pinIndex && destination>=0
        moving=false
        if (commit) dropped(pinIndex,destination)
    }
    Timer {
        interval: 30; repeat:true; running:grip.moving
        onTriggered:{
            const v=grip.view, dy=grip.pointerY<24 ? -9 : grip.pointerY>v.height-24 ? 9 : 0
            if (dy===0) return
            const extent=Math.min(v.contentHeight,grip.count*grip.stride)
            v.contentY=v.originY+Math.max(0,Math.min(extent-v.height,v.contentY-v.originY+dy))
            grip.trackPointer(grip.mouseX,grip.mouseY)
        }
    }
    Rectangle {
        anchors.fill:parent; radius:7
        color:grip.containsMouse ? grip.theme.accentSoft : "transparent"
        Glyph { anchors.centerIn:parent; name:grip.icon; size:17; color:grip.theme.accent }
    }
    Loader {
        parent:grip.view
        active:grip.moving
        z:100
        width:parent.width-12; x:6
        y:Math.min(parent.height-height,Math.max(0,grip.pointerY-height/2))
        sourceComponent:Rectangle {
            height:38; radius:9; color:grip.theme.surface; border.color:grip.theme.accent
            Label {
                anchors.fill:parent; anchors.margins:10; elide:Text.ElideRight
                textFormat:Text.PlainText; color:grip.theme.text
                text:(grip.destination+1)+"   "+grip.title
            }
        }
    }
    Rectangle {
        parent:grip.view; z:101; visible:grip.moving
        x:5; width:parent.width-10; height:2; color:grip.theme.accent
        y:grip.view.originY-grip.view.contentY+(grip.destination+(grip.destination>grip.pinIndex ? 1 : 0))*grip.stride
    }
}
