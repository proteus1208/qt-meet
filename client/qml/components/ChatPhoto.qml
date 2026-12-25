import QtQuick
import QtQuick.Controls
import QtMeet
import "../theme"

Item {
    id: photo
    property var mediaChat: Chat
    required property string fileId
    property string fileName
    property bool failed: false
    property bool pooled: false
    readonly property real ratio: picture.status === Image.Ready && picture.implicitWidth > 0
                                  ? picture.implicitHeight / picture.implicitWidth : 0.62
    readonly property Theme theme: Theme {}
    function load() {
        picture.source = ""
        failed = false
        if (fileId && visible && !pooled)
            picture.source = photo.mediaChat.preview(fileId)
    }
    onFileIdChanged: Qt.callLater(load)
    onVisibleChanged: if (visible) Qt.callLater(load)
    onPooledChanged: load()
    Component.onCompleted: load()
    Connections {
        target: photo.mediaChat
        function onPreviewReady(key, url) {
            if (photo.fileId !== key || photo.pooled) return
            photo.failed = !url.toString()
            picture.source = url
        }
    }
    Image {
        id: picture
        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        clip:true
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
        onTapped: Explorer.viewImage(Chat.attachmentUrl(photo.fileId), photo.fileName)
    }
}
