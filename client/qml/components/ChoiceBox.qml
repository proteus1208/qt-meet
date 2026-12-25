import QtQuick
import QtQuick.Controls
import "../theme"

ComboBox {
    id: control
    readonly property Theme theme: Theme {}
    implicitWidth: 180
    implicitHeight: 42
    padding: control.theme.gap
    leftPadding: mirrored ? 38 : 13
    rightPadding: mirrored ? 13 : 38
    spacing: control.theme.gapSm
    opacity: enabled ? 1 : 0.6
    HoverHandler { enabled: control.enabled; cursorShape: Qt.PointingHandCursor }
    indicator: Glyph {
        x: control.mirrored ? control.padding : control.width - width - control.padding
        anchors.verticalCenter: parent.verticalCenter
        size: 17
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
        color: control.theme.surfaceAlt
        Rectangle {
            anchors.fill: parent; anchors.margins: 2; radius: parent.radius-2
            color: control.theme.surfaceHover
            opacity: control.hovered ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 105 } }
        }
        border.color: control.visualFocus || control.down ? control.theme.accent : control.theme.border
        border.width: control.visualFocus ? 2 : 1

    }
    delegate: ItemDelegate {
        id: option
        required property int index
        width: ListView.view.width
        implicitHeight: 39
        leftPadding: 37
        rightPadding: 14
        hoverEnabled: true
        readonly property bool chosen: control.currentIndex === index
        ToolTip.visible: hovered && contentItem.truncated
        ToolTip.delay: 400
        ToolTip.text: text
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        Glyph {
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            visible: option.chosen
            name: "check"
            color: control.theme.accent
            size: 17
        }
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
            color: control.theme.accentSoft
            opacity: option.highlighted || option.hovered ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 85 } }
        }
    }
    popup: Popup {
        id: choices
        objectName: "choiceMenu"
        popupType: Popup.Item
        readonly property real room: control.Window.window ? control.Window.window.height : 640
        readonly property real top: control.mapToItem(null,0,0).y
        y: top + control.height + height + 16 > room && top > room - top - control.height
           ? -height - 5 : control.height + 5
        width: Math.max(186,control.width)
        padding: 6
        margins: 10
        height: Math.min(285, room - 28, control.count * 39 + 2 * padding)
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 100 }
            NumberAnimation { property: "scale"; from: 0.98; to: 1; duration: 120; easing.type: Easing.OutCubic }
        }
        onAboutToShow: Qt.callLater(function() {
            if (control.currentIndex >= 0) choices.contentItem.positionViewAtIndex(control.currentIndex,ListView.Contain)
        })
        background: PanelSurface {
            radius: control.theme.radiusSm
            color: control.theme.surface
            border.color: control.theme.border
        }
        contentItem: ListView {
            implicitHeight: contentHeight
            clip: true
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 80
            ScrollBar.vertical: ChatScrollBar {}
        }
    }
}
