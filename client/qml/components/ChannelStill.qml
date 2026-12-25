import QtQuick
import QtQuick.Controls
import "../theme"

Rectangle {
    id: still
    required property string channelId
    required property int order
    required property bool live
    required property bool video
    required property bool inView
    readonly property Theme theme: Theme {}
    readonly property bool watching: visible && inView && live && video && !!Window.window && Window.window.visible && Window.window.visibility !== Window.Minimized
    property string poster
    signal requested()
    function accept(id, url) {
        if (id === channelId && watching && url) poster=url
    }
    onChannelIdChanged: poster=""
    onLiveChanged: if (!live) poster=""
    onVideoChanged: if (!video) poster=""
    color: theme.dark ? "#0b1421" : theme.surfaceAlt
    radius: 9
    clip: true
    Timer {
        id: poll
        property bool first: true
        running: still.watching
        repeat: true
        interval: (first ? 120 : still.poster ? 13000 : 1700) + (still.order%16)*130
        onTriggered: { first=false; still.requested() }
    }
    Glyph {
        visible: frame.status!==Image.Ready
        anchors.centerIn: parent
        name: still.video ? "live" : "speaker"
        size: 36
        color: still.live ? still.theme.accent : still.theme.textDim
    }
    Image {
        id: frame
        anchors.fill: parent
        asynchronous: true; cache: false
        source: still.poster
        fillMode: Image.PreserveAspectFit
    }
    Rectangle {
        x: 9; y: 9
        width: badge.implicitWidth+18; height: 23; radius: 7
        color: still.live ? "#cb354e" : "#b1293445"
        Label {
            id: badge
            anchors.centerIn: parent
            color: "white"; font.pixelSize: 11; font.bold: true
            text: !still.live ? qsTr("OFFLINE") : still.video ? qsTr("LIVE") : qsTr("LIVE AUDIO")
        }
    }
}
