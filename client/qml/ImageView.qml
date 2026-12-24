import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "components"

Rectangle {
    id: page
    objectName: "ImageView"
    required property url sourceUrl
    required property string mediaName
    property real zoom: 1
    readonly property var host: Window.window
    color: "#0e1016"
    function scaleBy(n) { zoom = Math.max(1,Math.min(8,zoom*n)) }
    Flickable {
        id: viewport
        anchors.fill: parent
        anchors.bottomMargin: 66
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width * page.zoom
        contentHeight: height * page.zoom
        Image {
            id: picture
            width: viewport.contentWidth
            height: viewport.contentHeight
            source: page.sourceUrl
            sourceSize: Qt.size(4096,4096)
            asynchronous: true
            cache: false
            autoTransform: true
            fillMode: Image.PreserveAspectFit
            smooth: true
            TapHandler { onDoubleTapped: page.host.toggleFull() }
            WheelHandler {
                target: null
                onWheel: event => { page.scaleBy(event.angleDelta.y > 0 ? 1.2 : 1/1.2); event.accepted = true }
            }
        }
    }
    BusyIndicator { anchors.centerIn: parent; running: picture.status === Image.Loading }
    Label { anchors.centerIn: parent; color: "white"; visible: picture.status === Image.Error; text: qsTr("Cannot open this image.") }
    RowLayout {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 12
        spacing: 8
        ActionButton { glyph:"zoomOut"; hint: qsTr("Zoom out"); onClicked: page.scaleBy(0.8) }
        ActionButton { text: page.zoom === 1 ? qsTr("Fit") : Math.round(100 * page.zoom) + "%"; onClicked: page.zoom = 1 }
        ActionButton { glyph:"zoomIn"; hint: qsTr("Zoom in"); onClicked: page.scaleBy(1.25) }
        ActionButton { glyph: "expand"; hint: qsTr("Fullscreen"); onClicked: page.host.toggleFull() }
    }
}
