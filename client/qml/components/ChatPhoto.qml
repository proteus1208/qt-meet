import QtQuick
import QtQuick.Controls
import QtMeet
import "../theme"

Item {
    id: photo
    required property string fileId
    property bool failed: false
    property bool pooled: false
    readonly property real ratio: picture.status === Image.Ready && picture.implicitWidth > 0
                                  ? picture.implicitHeight / picture.implicitWidth : 0.62
    readonly property Theme theme: Theme {}
    function load() {
        picture.source = ""
        failed = false
        if (fileId && visible && !pooled)
            picture.source = Chat.preview(fileId)
    }
    onFileIdChanged: Qt.callLater(load)
    onVisibleChanged: if (visible) Qt.callLater(load)
    onPooledChanged: { if (pooled) zoom.close(); load() }
    Component.onCompleted: load()
    Connections {
        target: Chat
        function onPreviewReady(key, url) {
            if (photo.fileId !== key || photo.pooled) return
            photo.failed = !url.toString()
            picture.source = url
        }
    }
    Image {
        id: picture
        anchors.fill: parent
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        sourceSize.width: 640
        cache: false
    }
    Label {
        anchors.centerIn: parent
        visible: picture.status !== Image.Ready
        text: photo.failed || picture.status === Image.Error ? qsTr("No preview") : qsTr("Loading…")
        color: photo.theme.textMuted
        font.pixelSize: 12
    }
    TapHandler {
        enabled: picture.status === Image.Ready
        onTapped: zoom.open()
    }
    Popup {
        id: zoom
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: parent ? parent.width * 0.92 : 0
        height: parent ? parent.height * 0.91 : 0
        modal: true
        background: Rectangle { color: "#ee0a0e17"; radius: photo.theme.radius }
        Image {
            anchors.fill: parent
            source: zoom.opened ? picture.source : ""
            asynchronous: true
            fillMode: Image.PreserveAspectFit
        }
        ActionButton { anchors.right: parent.right; glyph: "close"; hint: qsTr("Close"); onClicked: zoom.close() }
    }
}
