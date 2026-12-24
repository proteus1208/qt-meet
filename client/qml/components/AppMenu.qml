import QtQuick
import QtQuick.Controls
import "../theme"

Menu {
    id: menu
    readonly property Theme theme: Theme {}
    popupType: Popup.Item
    padding: 6
    margins: 12
    implicitWidth: 236
    implicitHeight: Math.min(contentHeight + topPadding + bottomPadding,
                             menu.parent && menu.parent.Window.window ? menu.parent.Window.window.height - 32 : 600)
    background: PanelSurface { radius: 13 }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 75 }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: 95; easing.type: Easing.OutCubic }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 75 } }
}
