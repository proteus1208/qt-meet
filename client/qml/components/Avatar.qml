import QtQuick
import QtMeet
import "../theme"

Rectangle {
    id: root
    property var userId:0
    readonly property var account:!theme.admin && userId && typeof Session!=="undefined" ? Session.account : ({})
    readonly property double revision:Number(account.avatars?.[String(userId)] || 0)
    readonly property string portraitKey:visible && revision ? userId+"/"+revision : ""
    property string picture:""
    onPortraitKeyChanged:picture=portraitKey ? Session.portrait(userId,revision) : ""
    Connections {
        target:root.portraitKey ? Session : null
        function onPortraitReady(peer,version,image) {
            if (peer===root.userId && version===root.revision) root.picture=image
        }
    }
    property string name
    property int seed: 0
    property int presence: -1
    property int size: 42
    readonly property Theme theme: Theme {}
    implicitWidth: size
    implicitHeight: size
    radius: size / 2
    readonly property var shades: [
        ["#b799ff","#7155df"], ["#70c9ff","#2982df"], ["#ffad93","#eb536b"],
        ["#65dfb0","#18a785"], ["#ffca76","#ef8039"], ["#ff99cf","#d54da2"],
        ["#68dcea","#2099bf"]
    ][Math.abs(seed) % 7]
    gradient: Gradient {
        GradientStop { position: 0; color: root.shades[0] }
        GradientStop { position: 1; color: root.shades[1] }
    }
    Image {
        id:photo; anchors.fill:parent
        source:root.picture
        fillMode:Image.PreserveAspectCrop
    }
    Rectangle {
        visible:!!root.account.badges?.[String(root.userId)]?.frame
        anchors.fill:parent; anchors.margins:-3; radius:width/2
        border.width:2; border.color:root.theme.dark ? "#f9c969" : "#b67d18"; color:"transparent"
    }
    Text {
        visible:photo.status!==Image.Ready
        font.family: Qt.platform.os === "windows" ? "Segoe UI" : Qt.application.font.family
        anchors.centerIn: parent
        font.pixelSize: Math.round(root.size * 0.36)
        font.weight: Font.DemiBold
        color: "white"
        textFormat: Text.PlainText
        text: {
            const parts = root.name.replace(/\s*\[bot\]$/i,"").trim().split(/\s+/)
            return ((parts[0][0] || "?") + (parts.length > 1 ? parts[parts.length-1][0] : "")).toUpperCase()
        }
    }
    Rectangle {
        visible: root.presence >= 0
        width: 13; height: 13; radius: 7
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        color: [root.theme.textDim, root.theme.success, "#ffbc71", root.theme.danger][root.presence] || "transparent"
        border.color: root.theme.surface
        border.width: 2
    }
}
