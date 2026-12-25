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
    property bool allowFrame: true
    readonly property bool framed: allowFrame && !!account.badges?.[String(userId)]?.frame
    // Extra space for layouts that place other controls directly against the avatar.
    readonly property int frameTop: framed ? Math.ceil(size * 0.19) : 0
    readonly property int frameBottom: framed ? Math.ceil(size * 0.08) : 0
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
    Text {
        visible:photo.status!==Image.Ready
        font.family: Qt.platform.os === "windows" ? "Segoe UI" : Qt.application.font.family
        anchors.centerIn: parent
        font.pixelSize: Math.round(root.size * (root.framed ? 0.33 : 0.36))
        font.weight: Font.DemiBold
        color: "white"
        textFormat: Text.PlainText
        text: {
            const parts = root.name.replace(/\s*\[bot\]$/i,"").trim().split(/\s+/)
            return ((parts[0][0] || "?") + (parts.length > 1 ? parts[parts.length-1][0] : "")).toUpperCase()
        }
    }
    Loader {
        id: frame
        active: root.visible && root.framed
        // Center the circular opening, measured in the 1254 px artwork.
        // The crown and bottom jewel give the canvas asymmetric margins.
        width: Math.round(root.size * 1.28)
        height: width
        x: root.width / 2 - width * 615 / 1254
        y: root.height / 2 - height * 675 / 1254
        sourceComponent: Image {
            objectName: "premiumFrame"
            source: "../theme/PremiumFrame.png"
            sourceSize: Qt.size(frame.width, frame.height)
            asynchronous: true
            retainWhileLoading: true
            smooth: true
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
