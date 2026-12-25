import QtQuick

// Horizontal emoji rails also work with a vertical desktop mouse wheel.
Flickable {
    id: rail
    clip: true
    contentHeight: height
    flickableDirection: Flickable.HorizontalFlick
    boundsBehavior: Flickable.StopAtBounds
    onMovementStarted: slide.stop()
    function resetScroll() { slide.stop(); contentX=0 }
    function scrollBy(dx) {
        const start = slide.running ? slide.to : contentX
        slide.stop()
        slide.to = Math.min(Math.max(0,contentWidth-width),Math.max(0,start+dx))
        slide.start()
    }
    function reveal(cell) {
        if (!cell) return
        if (cell.x < contentX) scrollBy(cell.x-contentX)
        else if (cell.x+cell.width > contentX+width) scrollBy(cell.x+cell.width-contentX-width)
    }
    NumberAnimation {
        id: slide
        target: rail
        property: "contentX"
        duration: 170
        easing.type: Easing.OutCubic
    }
    WheelHandler {
        target: null
        onWheel: event => {
            if (!event.angleDelta.y && !event.pixelDelta.y) return
            event.accepted = true
            rail.scrollBy(-(event.pixelDelta.y || event.angleDelta.y*0.55))
        }
    }
}
