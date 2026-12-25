import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme"

Dialog {
    id:panel
    readonly property Theme dialogTheme:Theme {}
    property string confirmLabel
    property bool closeOnly:false
    property bool destructive:false
    modal:true
    padding:20
    margins:12
    background:PanelSurface {}
    header:Label {
        visible:!!panel.title
        text:panel.title; textFormat:Text.PlainText
        color:panel.dialogTheme.text; font.pixelSize:18; font.weight:Font.DemiBold
        leftPadding:panel.leftPadding; rightPadding:panel.rightPadding; topPadding:18
        wrapMode:Text.Wrap
    }
    footer:Item {
        visible:panel.closeOnly || !!panel.confirmLabel
        implicitHeight:visible ? 62 : 0
        RowLayout {
            anchors.right:parent.right; anchors.rightMargin:panel.rightPadding
            spacing:8
            ActionButton {
                kind:"secondary"; text:panel.closeOnly ? qsTr("Close") : qsTr("Cancel")
                onClicked:panel.reject()
            }
            ActionButton {
                objectName:"confirmAction"; visible:!panel.closeOnly
                kind:panel.destructive ? "danger":"primary"
                glyph:panel.destructive ? "trash" : ""
                text:panel.confirmLabel
                onClicked:panel.accept()
            }
        }
    }
}
