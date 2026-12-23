import QtQuick
import QtMultimedia
import QtMeet

VideoOutput {
    id: output
    fillMode: VideoOutput.PreserveAspectFit
    SoftwareVideo {
        anchors.fill: parent
        visible: GraphicsInfo.api === GraphicsInfo.Software
        sink: visible ? output.videoSink : null
    }
}
