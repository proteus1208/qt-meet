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
    property real cornerRadius: theme.radiusSm
    property bool trailing: false
    property bool alignLeft: false
    implicitHeight: 42
    readonly property real iconSpace: glyph ? iconSize + body.spacing : 0
    implicitWidth: text ? Math.ceil(label.implicitWidth) + iconSpace + 30 : implicitHeight
    padding: 0
    font.pixelSize: 14
    font.weight: Font.DemiBold
    opacity: enabled ? 1 : 0.45
    Accessible.name: text || hint
    ToolTip.visible: hovered && !down && !!hint
    ToolTip.delay: 450
    ToolTip.text: hint
    HoverHandler { enabled: control.enabled; cursorShape: Qt.PointingHandCursor }
    PressFeedback {
        ink: control.ink
        radius: control.cornerRadius
    }
    background: Rectangle {
        radius: control.cornerRadius
        readonly property bool hot: control.enabled && (control.hovered || control.down)
        color: {
            switch (control.kind) {
            case "primary": return control.theme.primary
            case "danger": return control.down ? "#962941" : hot ? "#c13b57" : "#b43451"
            case "selected": return control.theme.accentSoft
            case "quiet": return "transparent"
            default: return control.theme.surfaceAlt
            }
        }
        Rectangle {
            anchors.fill: parent
            anchors.margins: parent.border.width
            radius: Math.max(0,parent.radius-parent.border.width)
            color: control.kind==="primary" ? (control.down ? "#26000000" : "#20ffffff") : control.theme.surfaceHover
            opacity: parent.hot && control.kind!=="selected" && control.kind!=="danger" ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 105 } }
        }
        border.width: control.visualFocus ? 2 : control.kind === "secondary" ? 1 : 0
        border.color: control.visualFocus ? (control.kind === "primary" || control.kind === "danger"
                                             ? "white" : control.theme.accent) : control.theme.border

    }
    contentItem: Item {
        Row {
            id: body
            x: control.alignLeft ? 15 : Math.round((parent.width - width) / 2)
            anchors.verticalCenter: parent.verticalCenter
            layoutDirection: control.trailing ? Qt.RightToLeft : Qt.LeftToRight
            spacing: control.alignLeft ? 13 : 9
            Coin { visible:control.glyph==="coin"; size:control.iconSize; anchors.verticalCenter:parent.verticalCenter }
            Glyph {
                visible: !!control.glyph && control.glyph!=="coin"
                name: control.glyph
                size: control.iconSize
                color: control.ink
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                id: label
                width: Math.max(0, Math.min(Math.ceil(implicitWidth), control.availableWidth - control.iconSpace - (control.alignLeft ? 22 : 12)))
                elide: Text.ElideRight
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
