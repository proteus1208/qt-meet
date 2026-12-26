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
    property var overlay: ({})
    property var savedFrame: ({})
    function loadPortrait(data) {
        picture=data?.picture || ""
        overlay=data?.overlay || {}
        savedFrame=overlay.preset===12 ? overlay : (data?.savedFrame || {})
    }
    onPortraitKeyChanged:loadPortrait(portraitKey ? Session.portrait(userId,revision) : null)
    Connections {
        target:root.portraitKey ? Session : null
        function onPortraitReady(peer,version,image) {
            if (peer===root.userId && version===root.revision) root.loadPortrait(image)
        }
    }
    property string name
    property int seed: 0
    property int presence: -1
    property int size: 42
    property bool allowFrame: true
    property bool premiumFrame: !!account.badges?.[String(userId)]?.frame
    readonly property bool framed: allowFrame && premiumFrame
    // Extra space for layouts that place other controls directly against the avatar.
    readonly property int frameTop: 0
    readonly property int frameBottom: framed ? Math.ceil(size * 0.14) : 0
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
        GradientStop { position: 0; color: photo.status===Image.Ready ? "transparent" : root.shades[0] }
        GradientStop { position: 1; color: photo.status===Image.Ready ? "transparent" : root.shades[1] }
    }
    Image {
        id:photo; anchors.fill:parent
        source:root.picture
        fillMode:Image.PreserveAspectFit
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
        // The paired laurel branches share the portrait's horizontal center.
        width: Math.round(root.size * 1.28)
        height: width
        x: (root.width-width)/2
        y: (root.height-height)/2
        clip: root.overlay?.preset===12
        sourceComponent: Item {
            readonly property var spec:root.overlay || ({})
            readonly property bool custom:spec.preset===12
            Image {
                objectName: "premiumFrame"
                source: parent.custom ? (parent.spec.image || "") : parent.spec.preset ?
                    "../theme/frames/"+parent.spec.preset+".svg" : "../theme/Laurel.png"
                width: parent.custom ? root.size*(parent.spec.scale || 1.2) : frame.width
                height: width
                x:(frame.width-width)/2+(parent.spec.x || 0)*root.size
                y:(frame.height-height)/2+(parent.spec.y || 0)*root.size
                sourceSize: Qt.size(256,256)
                autoTransform:true
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                smooth: true
                mipmap:true
            }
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
