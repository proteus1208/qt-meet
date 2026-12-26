import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme"

// Clients fetch authenticated previews. The admin thread supplies a local URL
// only for the attachment already resolved by its conversation query.
Item {
    id:tile
    implicitHeight:content.implicitHeight
    required property var mediaChat
    required property string fileId
    required property string fileName
    required property string mime
    required property real size
    required property bool selected
    required property bool inView
    property url localUrl
    property string markedName
    property bool chosen:false
    property bool pooled:false
    readonly property Theme theme:Theme {}
    readonly property bool photo:mime.startsWith("image/")
    readonly property bool video:mime.startsWith("video/")
    readonly property bool voice:mime.startsWith("audio/")
    readonly property bool visual:video || photo
    signal play()
    signal stop()
    signal download()
    signal open(bool video)
    component SelectionTint: Rectangle {
        required property bool chosen
        anchors.fill: parent; z: 2
        color: "#4499df"; opacity: chosen ? 0.42 : 0
        Behavior on opacity { NumberAnimation { duration: 140 } }
    }
    component MediaCorners: Item {
        anchors.fill: parent
        required property color fill
        z: 3
        id: corners
        Repeater {
            model: 4
            Canvas {
                required property int index
                width: 14; height: width
                x: index===0 || index===3 ? 0 : corners.width-width
                y: index<2 ? 0 : corners.height-height
                rotation: index*90
                property color ink: corners.fill
                onInkChanged: requestPaint()
                onPaint: {
                    const c=getContext("2d")
                    c.clearRect(0,0,width,height)
                    c.fillStyle=ink
                    c.beginPath()
                    c.moveTo(0,0)
                    c.lineTo(width,0)
                    c.arc(width,height,width,-Math.PI/2,-Math.PI,true)
                    c.closePath()
                    c.fill()
                }
            }
        }
    }
    Column {
        id:content
        width:parent.width
        spacing:2
        Loader {
            width:parent.width
            active:tile.visible && !tile.pooled && !!tile.fileId && (tile.visual || tile.voice)
            visible:active
            height:!active ? 0 : tile.photo ? Math.min(300,Math.max(85,width*(item?.ratio || 0.62))) : tile.video ? Math.max(120,width*9/16) : 48
            sourceComponent:tile.photo ? picture : tile.video ? movie : sound
        }
        Component {
            id:picture
            ChatPhoto {
                mediaChat:tile.mediaChat; fileId:tile.fileId; fileName:tile.fileName; localUrl:tile.localUrl
                onOpenRequested:tile.open(false)
            }
        }
        Component {
            id:movie
            ChatVideo {
                mediaChat:tile.mediaChat; fileId:tile.fileId; fileName:tile.fileName; localUrl:tile.localUrl
                selected:tile.selected; inView:tile.inView
                onStartPlayback:tile.play()
                onStopPlayback:tile.stop()
                onOpenRequested:tile.open(true)
            }
        }
        Component {
            id:sound
            VoicePlayer {
                mediaChat:tile.mediaChat; fileId:tile.fileId; selected:tile.selected; localUrl:tile.localUrl
                note:tile.fileName.startsWith("Voice-") && tile.fileName.endsWith(".ogg") && tile.size<=4194304
                onStart:tile.play()
                onStop:tile.stop()
            }
        }
        RowLayout {
            visible:!tile.visual
            width:parent.width
            spacing:tile.theme.gapSm
            Glyph { name:"file"; size:23; visible:!tile.voice; color:tile.theme.text }
            ColumnLayout {
                Layout.fillWidth:true; spacing:2
                Label {
                    Layout.fillWidth:true
                    text:tile.markedName || (tile.voice && tile.fileName.startsWith("Voice-") ? qsTr("Voice message") : tile.fileName)
                    textFormat:tile.markedName ? Text.RichText : Text.PlainText
                    elide:Text.ElideMiddle; font.weight:Font.DemiBold
                }
                Label { text:tile.theme.formatBytes(tile.size); font.pixelSize:12 }
            }
            ActionButton { glyph:"download"; hint:qsTr("Save attachment"); implicitHeight:35; onClicked:tile.download() }
        }
    }
    Loader {
        anchors.fill:parent; z:2
        active:tile.visual && tile.visible && !tile.pooled
        sourceComponent:Item {
            Item {
                width:tile.width; height:tile.height
                SelectionTint { chosen:tile.chosen }
                MediaCorners { fill:tile.theme.chatBg }
                Row {
                    spacing:4; z:4
                    anchors.top:parent.top; anchors.right:parent.right; anchors.margins:5
                    ActionButton {
                        visible:tile.video; implicitHeight:32; ink:"white"
                        background:Rectangle { color:"#98081624"; radius:16 }
                        glyph:"expand"; hint:qsTr("Open in video player")
                        onClicked:tile.open(true)
                    }
                    ActionButton {
                        glyph:"download"; implicitHeight:32; ink:"white"; hint:qsTr("Save attachment")
                        background:Rectangle { color:"#98081624"; radius:16 }
                        onClicked:tile.download()
                    }
                }
            }
        }
    }
}
