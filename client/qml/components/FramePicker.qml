import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs
import QtMeet

AppDialog {
    id: picker
    objectName:"framePicker"
    parent:Overlay.overlay
    anchors.centerIn:parent
    width:Math.min(480,parent.width-28)
    title:qsTr("Premium avatar frame")
    property int preset
    property string picture
    property string custom
    property url upload
    property real factor
    property real dx
    property real dy
    property bool saving:false
    property string error
    readonly property var names:["Laurel","Aurora","Rose","Evergreen","Solstice","Glacier","Orbit","Halo","Lynx","Signal","Bloom","Midnight"]
    function begin(face) {
        preset=Number(face.overlay?.preset || 0)
        picture=face.picture
        custom=face.savedFrame?.image || ""
        factor=face.savedFrame?.scale || 1.2
        dx=face.savedFrame?.x || 0
        dy=face.savedFrame?.y || 0
        upload=""
        error=""
        open()
    }
    function center() { dx=0; dy=0 }
    function clamp(a) { return Math.min(0.75,Math.max(-0.75,a)) }
    Connections {
        target:Session
        function onAccountResult(message,failed) {
            if (!picker.saving) return
            picker.saving=false
            if (failed) picker.error=message
            else picker.close()
        }
    }
    Dialogs.FileDialog {
        id:choose
        nameFilters:[qsTr("Frame images (*.png)")]
        onAccepted:{
            picker.preset=12
            picker.custom=selectedFile.toString()
            picker.upload=selectedFile
            picker.center()
            picker.factor=1.2
            picker.error=""
        }
    }
    contentItem:ColumnLayout {
        spacing:10
        Rectangle {
            Layout.fillWidth:true
            Layout.preferredHeight:Math.min(200,Math.max(110,picker.parent.height-474))
            radius:14; color:picker.dialogTheme.surfaceAlt
            Avatar {
                id:face
                anchors.centerIn:parent
                size:Math.floor(parent.height/1.46)
                name:Session.displayName; seed:Session.userId; picture:picker.picture
                premiumFrame:true
                overlay:({preset:picker.preset,image:picker.custom,scale:picker.factor,x:picker.preset===12?picker.dx:0,y:picker.preset===12?picker.dy:0})
                Rectangle {
                    visible:drag.pressed
                    anchors.fill:parent; radius:width/2; color:"transparent"
                    border.color:"#bcffffff"
                }
            }
            MouseArea {
                id:drag
                anchors.fill:parent; enabled:picker.preset===12
                cursorShape:pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                property point origin
                onPressed:m=>origin=Qt.point(m.x-picker.dx*face.size,m.y-picker.dy*face.size)
                onPositionChanged:m=>{
                    if (!pressed) return
                    picker.dx=picker.clamp((m.x-origin.x)/face.size)
                    picker.dy=picker.clamp((m.y-origin.y)/face.size)
                }
                onWheel:w=>picker.factor=Math.min(2.5,Math.max(0.5,picker.factor+w.angleDelta.y/1200))
            }
        }
        GridLayout {
            columns:6; columnSpacing:4; rowSpacing:4
            Layout.fillWidth:true
            Repeater {
                model:picker.visible ? 12 : 0
                delegate:Rectangle {
                    required property int index
                    Layout.fillWidth:true; Layout.preferredWidth:1; implicitHeight:62
                    color:picker.preset===index || hover.hovered ? picker.dialogTheme.surfaceAlt : "transparent"
                    border.color:picker.preset===index ? picker.dialogTheme.accent : "transparent"; radius:10
                    Avatar {
                        anchors.centerIn:parent
                        size:Math.min(parent.width*0.7,42); picture:picker.picture
                        name:Session.displayName; seed:Session.userId
                        premiumFrame:true; overlay:({preset:parent.index})
                    }
                    HoverHandler { id:hover; cursorShape:Qt.PointingHandCursor }
                    TapHandler { onTapped:picker.preset=parent.index }
                    ToolTip.visible:hover.hovered
                    ToolTip.text:picker.names[index]
                }
            }
        }
        RowLayout {
            ActionButton { text:qsTr("Upload frame"); glyph:"image"; onClicked:choose.open() }
            ActionButton { visible:!!picker.custom; text:qsTr("My frame"); kind:picker.preset===12?"selected":"quiet"; onClicked:picker.preset=12 }
            Item { Layout.fillWidth:true }
            ActionButton { visible:picker.preset===12; text:qsTr("Center"); kind:"quiet"; onClicked:picker.center() }
        }
        RowLayout {
            visible:picker.preset===12
            Label { text:qsTr("Size") }
            ValueSlider { Layout.fillWidth:true; from:0.5; to:2.5; value:picker.factor; onMoved:picker.factor=value }
            Label { text:Math.round(picker.factor*100)+"%" }
        }
        Label {
            Layout.fillWidth:true; wrapMode:Text.Wrap
            color:picker.error ? picker.dialogTheme.danger : picker.dialogTheme.textMuted
            text:picker.error || (picker.preset===12 ? qsTr("Drag to align the frame. Scroll to resize.") : qsTr("Choose a design or upload a transparent PNG."))
        }
        RowLayout {
            Item { Layout.fillWidth:true }
            ActionButton { text:qsTr("Cancel"); kind:"quiet"; onClicked:picker.close() }
            ActionButton {
                text:qsTr("Save frame"); kind:"primary"; enabled:!Session.accountBusy && !picker.saving
                onClicked:{
                    picker.saving=true
                    Session.accountAction({op:"OVERLAY",preset:picker.preset,source:picker.upload,
                        scale:picker.factor,x:picker.dx,y:picker.dy})
                }
            }
        }
    }
}
