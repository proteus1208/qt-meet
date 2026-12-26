import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme"

AppDialog {
    id: crop
    parent: Overlay.overlay
    anchors.centerIn:parent
    width: Math.min(408,parent.width-36)
    modal:true
    title:qsTr("Adjust photo")
    property url photo
    property real zoom:1
    property real cx:0.5
    property real cy:0.5
    signal save(url source,real factor,real offsetX,real offsetY)
    function begin(file) {
        photo=file; zoom=1; cx=cy=0.5; open()
    }
    contentItem:ColumnLayout {
        spacing:16
        Item {
            id:viewport
            Layout.alignment:Qt.AlignHCenter; implicitWidth:Math.min(290,crop.width-64); implicitHeight:implicitWidth
            clip:true
            Image {
                id:picture
                source:crop.photo; autoTransform:true; asynchronous:true; cache:false
                readonly property real factor:viewport.width/Math.max(1,Math.min(implicitWidth,implicitHeight))*crop.zoom
                width:implicitWidth*factor; height:implicitHeight*factor
                x:(viewport.width-width)*crop.cx; y:(viewport.height-height)*crop.cy
            }
            Canvas {
                anchors.fill:parent
                onPaint:{
                    const c=getContext("2d")
                    c.clearRect(0,0,width,height)
                    c.fillStyle="#bd060917"
                    c.beginPath(); c.rect(0,0,width,height)
                    c.arc(width/2,height/2,width/2-1,0,2*Math.PI,true); c.fill()
                    c.beginPath(); c.arc(width/2,height/2,width/2-1,0,2*Math.PI)
                    c.strokeStyle="white"; c.lineWidth=2; c.stroke()
                }
            }
            MouseArea {
                anchors.fill:parent; cursorShape:pressed?Qt.ClosedHandCursor:Qt.OpenHandCursor
                property real sx; property real sy
                onPressed:m=>{ sx=m.x+(picture.width-width)*crop.cx; sy=m.y+(picture.height-height)*crop.cy }
                onPositionChanged:m=>{
                    if (picture.width>width) crop.cx=Math.min(1,Math.max(0,(sx-m.x)/(picture.width-width)))
                    if (picture.height>height) crop.cy=Math.min(1,Math.max(0,(sy-m.y)/(picture.height-height)))
                }
                onWheel:w=>crop.zoom=Math.min(8,Math.max(1,crop.zoom*Math.pow(1.12,w.angleDelta.y/120)))
            }
        }
        Label { text:picture.status===Image.Error ? qsTr("Unable to open this picture") : qsTr("Drag to position · Scroll to zoom"); Layout.alignment:Qt.AlignHCenter }
        ValueSlider { Layout.fillWidth:true; from:1; to:8; value:crop.zoom; onMoved:crop.zoom=value }
        RowLayout {
            Item { Layout.fillWidth:true }
            ActionButton { text:qsTr("Cancel"); kind:"quiet"; onClicked:crop.close() }
            ActionButton { text:qsTr("Save photo");kind:"primary";enabled:picture.status===Image.Ready; onClicked:{ crop.save(crop.photo,crop.zoom,crop.cx,crop.cy);crop.close() } }
        }
    }
}
