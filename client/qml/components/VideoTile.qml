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
    property bool primary: false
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

    color: output.visible ? "#080a0e" : primary ? "#14171c" : "#20242c"
    radius: primary ? 0 : theme.radius
    border.width: primary ? 0 : speaking ? 2 : 1
    border.color: speaking ? "#46daa6" : "#2f384e"
    clip: true

    VideoSurface {
        id: output
        visible: tile.videoOn && sourceRect.width > 0
        anchors.fill: parent
        anchors.margins: tile.border.width
        // Keep correct frame ratio (letterbox/pillarbox); do not crop ultrawide screens.
        fillMode: VideoOutput.PreserveAspectFit
    }

    Item {
        anchors.centerIn: portrait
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
            scale: 1 + parent.level * 0.48
        }
        Rectangle {
            anchors.fill: parent
            radius: width/2
            color: tile.theme.accent
            opacity: 0.4
            scale: 1 + parent.level * 0.24
        }
    }
    Column {
        visible:tile.screenShare && !output.visible
        anchors.centerIn:parent
        spacing:10
        Glyph { anchors.horizontalCenter:parent.horizontalCenter; name:"screen"; size:36; color:"#9dc4ed" }
        Label {
            visible:tile.width>220 && tile.height>130
            text:qsTr("Waiting for screen…")
            color:"#ccd5df"; font.pixelSize:14
        }
    }
    Avatar {
        id: portrait
        gradient: null
        color: shades[1]
        visible: !output.visible && !tile.screenShare
        anchors.centerIn: parent
        anchors.verticalCenterOffset: tile.primary ? (tile.height<300 ? -18 : -28) : -6
        size: Math.min(tile.primary ? 136 : 112, Math.round(Math.min(tile.width, tile.height) * 0.36))
        name: tile.displayName
        userId: tile.seed
        seed: tile.seed % 10000
    }

    Label {
        visible: tile.primary && portrait.visible
        anchors.top: portrait.bottom
        anchors.topMargin: Math.min(38,tile.height*0.078)
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(implicitWidth,tile.width-20)
        text: tile.displayName
        font.pixelSize: tile.height<300 ? 17 : 24
        font.weight: Font.DemiBold
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: "white"
    }
    Rectangle {
        id: caption
        visible: !tile.primary || (!tile.audioOn && tile.height>300)
        anchors.left: parent.left; anchors.leftMargin: 12
        anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        width: Math.max(0,Math.min(tile.width-24,names.implicitWidth+22))
        height: 30
        radius: 15
        color: "#b5090d17"
        Row {
            id: names
            anchors.centerIn: parent
            spacing: 7
            Glyph {
                anchors.verticalCenter: parent.verticalCenter
                name: !tile.audioOn ? "micOff" : tile.screenShare ? "screen" : "mic"
                color: !tile.audioOn ? "#ff98ab" : tile.speaking ? "#49dfae" : "#e2e9fa"
                size: 15
            }
            Label {
                visible: tile.width>=86
                text: tile.screenShare ? tile.displayName : tile.primary ? qsTr("Muted") : tile.isLocal ? qsTr("You") : tile.displayName
                width: Math.max(0,Math.min(implicitWidth,tile.width-70))
                elide: Text.ElideRight
                textFormat: Text.PlainText
                color: "white"; font.pixelSize: 13; font.weight: Font.DemiBold
            }
        }
    }
}
