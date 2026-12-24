import QtQuick
import QtQuick.Controls
import QtMultimedia

// This preview has no connection to the session's encoder or network.
VideoSurface {
    id: preview
    required property capturableWindow targetWindow
    readonly property bool ready: sourceRect.width > 0 && capture.active && !capture.error
    property bool initialized: false
    function stopPreview() { capture.stop() }
    function updatePreview() {
        capture.stop()
        if (preview.clearOutput) preview.clearOutput()
        capture.window = targetWindow
        if (targetWindow.isValid) capture.start()
    }
    CaptureSession {
        videoOutput: preview
        windowCapture: WindowCapture { id: capture }
    }
    onTargetWindowChanged: if (initialized) updatePreview()
    Component.onCompleted: { initialized = true; updatePreview() }
    Component.onDestruction: capture.stop()
    Label {
        anchors.centerIn: parent
        width: parent.width - 10
        font.pixelSize: 12
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        visible: !preview.ready
        text: capture.error || !preview.targetWindow.isValid ? qsTr("Preview unavailable") : qsTr("Loading preview…")
        color: "white"
    }
}
