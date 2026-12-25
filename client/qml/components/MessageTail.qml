import QtQuick

Canvas {
    required property bool outgoing
    width:8; height:12; y:parent.height-height
    x:outgoing ? parent.width-1 : 1-width
    transform:Scale { origin.x:4; xScale:outgoing ? 1:-1 }
    required property color fill
    onFillChanged: requestPaint()
    onVisibleChanged: if (visible) requestPaint()
    onPaint: {
        const ctx=getContext("2d")
        ctx.clearRect(0,0,width,height)
        ctx.fillStyle=fill
        ctx.beginPath()
        ctx.moveTo(0,0); ctx.lineTo(1,0)
        ctx.bezierCurveTo(1,6,3,9,7.5,11.3)
        ctx.quadraticCurveTo(8,12,6.5,12)
        ctx.lineTo(0,12); ctx.closePath(); ctx.fill()
    }
}
