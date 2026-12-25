import QtQuick
import QtQuick.Controls
import QtMultimedia

// One small frame per visible tile. No permanent screen or camera session.
VideoSurface {
    id: preview
    required property var desktop
    property capturableWindow targetWindow
    property int displayIndex: -2
    readonly property bool ready: sourceRect.width > 0
    property bool requested: false
    function request() {
        if (!desktop || requested) return
        requested = true
        if (displayIndex === -2) desktop.previewWindow(targetWindow, videoSink)
        else desktop.previewDisplay(displayIndex, videoSink)
    }
    Component.onCompleted: request()
    Column {
        anchors.centerIn: parent
        visible: !preview.ready
        spacing: 5
        Glyph { anchors.horizontalCenter: parent.horizontalCenter; size: 22; color: "#a5b0c4"; name: preview.displayIndex === -2 ? "panel" : "screen" }
        Label {
            visible: parent.parent.height > 60
            color: "#b5bed1"
            font.pixelSize: 12
            text: timeout.running ? qsTr("Loading…") : qsTr("Preview unavailable")
        }
    }
    Timer { id: timeout; running: !preview.ready; interval: 3000 }
}
