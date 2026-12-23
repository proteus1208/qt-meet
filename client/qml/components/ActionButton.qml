import QtQuick
import QtQuick.Controls
import "../theme"

Button {
    id: control
    readonly property Theme theme: Theme {}
    property string glyph
    property string kind: "secondary" // primary, secondary, quiet, selected, danger
    property string hint
    property color ink: kind === "primary" || kind === "danger" ? "white"
                         : kind === "selected" ? theme.accent
                         : kind === "quiet" ? theme.textMuted : theme.text
    property int iconSize: 19
    property bool trailing: false
    property bool alignLeft: false
    implicitHeight: 42
    implicitWidth: text ? body.implicitWidth + 30 : implicitHeight
    padding: 0
    font.pixelSize: 14
    font.weight: Font.DemiBold
    opacity: enabled ? 1 : 0.45
    Accessible.name: text || hint
    ToolTip.visible: hovered && !!hint
    ToolTip.delay: 450
    ToolTip.text: hint
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    background: Rectangle {
        radius: control.theme.radiusSm
        readonly property color base: ({
            primary: control.theme.primary, selected: control.theme.accentSoft,
            danger: "#b43451", quiet: "transparent"
        })[control.kind] || control.theme.surfaceAlt
        color: control.down ? control.theme.surfaceHover
               : control.hovered ? (control.kind === "quiet" ? control.theme.surfaceAlt : Qt.lighter(base, 1.17)) : base
        border.width: control.visualFocus ? 2 : control.kind === "secondary" ? 1 : 0
        border.color: control.visualFocus ? control.theme.accent : control.theme.border
        Behavior on color { ColorAnimation { duration: 100 } }
    }
    contentItem: Item {
        Row {
            id: body
            x: control.alignLeft ? 15 : Math.round((parent.width - width) / 2)
            anchors.verticalCenter: parent.verticalCenter
            layoutDirection: control.trailing ? Qt.RightToLeft : Qt.LeftToRight
            spacing: control.alignLeft ? 13 : 9
            Glyph {
                visible: !!control.glyph
                name: control.glyph
                size: control.iconSize
                color: control.ink
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: !!control.text
                text: control.text
                font: control.font
                textFormat: Text.PlainText
                color: control.ink
            }
        }
    }
}
