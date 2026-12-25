import QtQuick
import QtQuick.Controls
import QtMeet
import QtQuick.Layouts
import "components"

Rectangle {
    id: page
    objectName: "ImageView"
    required property url sourceUrl
    required property string mediaName
    readonly property var pdf: /\.pdf$/i.test(mediaName) ? Explorer.openPdf(page,sourceUrl) : null
    property real zoom: 1
    readonly property var host: Window.window
    color: "#101216"
    function scaleBy(factor, px=viewport.width/2, py=viewport.height/2) {
        const next=Math.max(1,Math.min(12,zoom*factor))
        if (next===zoom) return
        viewport.cancelFlick()
        // Use viewport coordinates and the actual clamped ratio. Both axes
        // include letterboxing so a point under the pointer stays stationary.
        const ratio=next/zoom
        const x=(viewport.contentX+px)*ratio-px
        const y=(viewport.contentY+py)*ratio-py
        zoom=next
        viewport.contentX=Math.max(0,Math.min(x,viewport.width*(zoom-1)))
        viewport.contentY=Math.max(0,Math.min(y,viewport.height*(zoom-1)))
    }
    onSourceUrlChanged: if (viewport) scaleBy(0)
    Flickable {
        id: viewport
        objectName: "imageViewport"
        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width*page.zoom
        contentHeight: height*page.zoom
        interactive: page.zoom>1
        Image {
            id: picture
            width: viewport.contentWidth
            height: viewport.contentHeight
            source: page.pdf ? page.pdf.image : page.sourceUrl
            sourceSize: Qt.size(4096,4096)
            asynchronous: true
            cache: false
            autoTransform: true
            fillMode: Image.PreserveAspectFit
            smooth: true
            TapHandler { onDoubleTapped: page.host.toggleFull() }
            HoverHandler { cursorShape: page.zoom>1 ? (viewport.dragging ? Qt.ClosedHandCursor : Qt.OpenHandCursor) : Qt.ArrowCursor }
        }
        WheelHandler {
            parent: viewport
            target: null
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: event => {
                const delta=event.pixelDelta.y || event.angleDelta.y
                if (delta) {
                    const pos=viewport.mapFromItem(null,point.scenePosition.x,point.scenePosition.y)
                    page.scaleBy(Math.pow(1.2,delta/120),pos.x,pos.y)
                }
                event.accepted=true
            }
        }
    }
    BusyIndicator { anchors.centerIn: parent; running: picture.status===Image.Loading || !!page.pdf?.busy }
    Label { anchors.centerIn: parent; color: "white"; visible: picture.status===Image.Error || (!!page.pdf && !page.pdf.busy && !page.pdf.image.toString())
        text: page.pdf ? qsTr("Cannot open this PDF.") : qsTr("Cannot open this image.") }
    component Tool: ActionButton {
        id: tool
        kind: "quiet"; ink: "white"; implicitHeight: 36
        cornerRadius: 18; iconSize: 19
        background: Rectangle {
            color: tool.down ? "#66ffffff" : tool.hovered || tool.visualFocus ? "#32ffffff" : "transparent"
            radius: height/2
        }
    }
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 16
        width: tools.implicitWidth+16
        height: 50
        radius: 25; color: "#ea1d222b"; border.color: "#45ffffff"
        RowLayout {
            id: tools
            anchors.centerIn: parent
            spacing: 4
            Tool { visible: !!page.pdf; glyph:"back"; hint: qsTr("Previous page"); enabled: !!page.pdf && !page.pdf.busy && page.pdf.number>1; onClicked: page.pdf.goTo(page.pdf.number-1) }
            Label { visible: !!page.pdf; color:"white"; text: page.pdf ? page.pdf.number+" / "+page.pdf.pages : "" }
            Tool { objectName:"nextPdfPage"; visible: !!page.pdf; glyph:"next"; hint: qsTr("Next page"); enabled: !!page.pdf && !page.pdf.busy && page.pdf.number<page.pdf.pages; onClicked: page.pdf.goTo(page.pdf.number+1) }
            Tool { glyph:"zoomOut"; hint: qsTr("Zoom out"); enabled: page.zoom>1; onClicked: page.scaleBy(0.8) }
            Tool {
                text: page.zoom===1 ? qsTr("Fit") : Math.round(100*page.zoom)+"%"
                hint: qsTr("Fit to window")
                Layout.preferredWidth: 78
                onClicked: page.scaleBy(0)
            }
            Tool { glyph:"zoomIn"; hint: qsTr("Zoom in"); enabled: page.zoom<12; onClicked: page.scaleBy(1.25) }
            Rectangle { Layout.leftMargin: 5; Layout.rightMargin: 5; implicitWidth: 1; implicitHeight: 18; color: "#38ffffff" }
            Tool {
                objectName: "imageFullscreen"
                glyph: page.host?.full ? "collapse" : "expand"
                hint: page.host?.full ? qsTr("Exit fullscreen") : qsTr("Fullscreen")
                onClicked: page.host.toggleFull()
            }
        }
    }
    Rectangle {
        anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 14
        visible: !!page.host?.full
        width: 42; height: 42; radius: 21
        color: "#e51d222b"; border.color: "#45ffffff"
        Tool {
            objectName: "closeImage"
            anchors.centerIn: parent
            glyph: "close"; hint: qsTr("Close image")
            onClicked: page.host.close()
        }
    }
}
