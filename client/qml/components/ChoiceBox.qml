import QtQuick
import QtQuick.Controls
import "../theme"

ComboBox {
    id: control
    readonly property Theme theme: Theme {}
    implicitWidth: 180
    implicitHeight: 42
    padding: control.theme.gap
    spacing: control.theme.gapSm
    opacity: enabled ? 1 : 0.6
    HoverHandler { enabled: control.enabled; cursorShape: Qt.PointingHandCursor }
    indicator: Glyph {
        x: control.mirrored ? control.padding : control.width - width - control.padding
        anchors.verticalCenter: parent.verticalCenter
        name: "chevron"
        color: control.down ? control.theme.accent : control.theme.textMuted
        rotation: control.popup.visible ? 180 : 0
        Behavior on rotation { NumberAnimation { duration: 140 } }
    }
    contentItem: Text {
        text: control.displayText
        color: control.theme.text
        verticalAlignment: Text.AlignVCenter
        font: control.font
        textFormat: Text.PlainText
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: control.theme.radiusSm
        color: control.hovered ? control.theme.surfaceHover : control.theme.surfaceAlt
        border.color: control.visualFocus || control.down ? control.theme.accent : control.theme.border
        border.width: control.visualFocus ? 2 : 1
        Behavior on color { ColorAnimation { duration: 100 } }
    }
    delegate: ItemDelegate {
        id: option
        required property int index
        width: ListView.view.width
        text: control.textAt(index)
        highlighted: control.highlightedIndex === index
        contentItem: Text {
            text: option.text
            textFormat: Text.PlainText
            verticalAlignment: Text.AlignVCenter
            font.family: control.font.family
            font.pixelSize: 14
            font.weight: option.index === control.currentIndex ? Font.DemiBold : Font.Normal
            color: option.index === control.currentIndex ? control.theme.accent : control.theme.text
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: 7
            color: option.highlighted ? control.theme.accentSoft : "transparent"
        }
    }
    popup: Popup {
        y: control.height + 4
        width: control.width
        padding: 5
        margins: 8
        height: Math.min(260, contentItem.implicitHeight + 2 * padding)
        background: Rectangle {
            radius: control.theme.radiusSm
            color: control.theme.surface
            border.color: control.theme.border
        }
        contentItem: ListView {
            implicitHeight: contentHeight
            clip: true
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            ScrollBar.vertical: ScrollBar {}
        }
    }
}
