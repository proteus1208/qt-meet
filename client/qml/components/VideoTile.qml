import QtQuick
import QtQuick.Controls
import QtMultimedia
import "../theme"

Rectangle {
    id: tile

    property string displayName
    property bool audioOn: true
    property bool videoOn: true
    property double seed: 0
    property int voiceLevel: 0
    readonly property bool speaking: audioOn && voiceLevel > 0
    property bool isLocal: false
    property bool screenShare: false
    property alias videoSink: output.videoSink
    /// Width / height of the current frame (16:9 until the first frame arrives).
    readonly property real contentAspect: {
        const w = output.sourceRect.width
        const h = output.sourceRect.height
        if (w > 0 && h > 0)
            return w / h
        return 16 / 9
    }

    readonly property Theme theme: Theme {}

    color: theme.surfaceAlt
    radius: theme.radius
    border.width: speaking ? 2 : 1
    border.color: speaking ? theme.success : theme.border
    clip: true

    VideoSurface {
        id: output
        visible: tile.videoOn && sourceRect.width > 0
        anchors.fill: parent
        anchors.margins: 1
        // Keep correct frame ratio (letterbox/pillarbox); do not crop ultrawide screens.
        fillMode: VideoOutput.PreserveAspectFit
    }

    Item {
        anchors.centerIn: parent
        visible: portrait.visible && level > 0.01
        width: portrait.width
        height: width
        property real level: tile.audioOn && portrait.visible ? tile.voiceLevel / 12 : 0
        Behavior on level { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
        Rectangle {
            anchors.fill: parent
            radius: width/2
            color: tile.theme.primary
            opacity: 0.22
            scale: 1 + parent.level * 0.64
        }
        Rectangle {
            anchors.fill: parent
            radius: width/2
            color: tile.theme.accent
            opacity: 0.4
            scale: 1 + parent.level * 0.32
        }
    }
    Avatar {
        id: portrait
        visible: !output.visible
        anchors.centerIn: parent
        size: Math.min(120, Math.round(Math.min(tile.width, tile.height) * 0.41))
        name: tile.displayName
        seed: tile.seed % 10000
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 36
        gradient: Gradient {
            GradientStop { position: 0.0; color: "transparent" }
            GradientStop { position: 1.0; color: "#f20b0e17" }
        }
    }

    Row {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 10
        spacing: 6

        Label {
            text: {
                if (tile.screenShare)
                    return qsTr("%1 · screen").arg(tile.displayName)
                return tile.displayName
            }
            width: Math.min(implicitWidth, Math.max(0, tile.width - 78))
            elide: Text.ElideRight
            textFormat: Text.PlainText
            color: "white"
            font.pixelSize: 13
            font.bold: true
        }
        Label {
            visible: !tile.audioOn
            text: qsTr("muted")
            color: "#ffadb6"
            font.pixelSize: 12
        }
    }

    Rectangle {
        visible: tile.isLocal
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: tile.theme.gapSm
        width: localLabel.implicitWidth + 12
        height: 22
        radius: 6
        color: theme.accentSoft
        Label {
            id: localLabel
            anchors.centerIn: parent
            text: qsTr("You")
            color: theme.accent
            font.pixelSize: 11
        }
    }
}
