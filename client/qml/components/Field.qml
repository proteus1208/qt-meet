import QtQuick
import QtQuick.Controls
import "../theme"

TextField {
    id: field
    ContextMenu.menu: EditMenu { editor:field }
    property string glyph
    readonly property Theme theme: Theme {}
    implicitHeight: 48
    implicitWidth: 180
    leftPadding: glyph ? 45 : 15
    rightPadding: 14
    font.pixelSize: 15
    color: theme.text
    placeholderTextColor: theme.textDim
    selectionColor: theme.primary
    selectedTextColor: "white"
    selectByMouse: true
    opacity: enabled ? 1 : 0.55
    background: Rectangle {
        color: field.theme.surface
        border.color: field.activeFocus ? field.theme.accent : field.hovered ? field.theme.textDim : field.theme.border
        border.width: field.activeFocus ? 2 : 1
        radius: field.theme.radiusSm
        Behavior on border.color { ColorAnimation { duration: 110 } }
        Glyph {
            x: 15
            anchors.verticalCenter: parent.verticalCenter
            name: field.glyph
            color: field.activeFocus ? field.theme.accent : field.theme.textDim
            visible: !!field.glyph
            size: 19
        }
    }
}
