import QtQuick
import QtQuick.Controls
import QtMeet

Popup {
    id: popup
    objectName: "spacesPopup"
    required property var controller
    property alias selectedId: panel.selectedId
    signal enterChat(var space)
    function createNew(channel) { createChild(channel,0) }
    function createChild(channel,parentId) {
        showDirectory(0)
        panel.beginCreate(channel,parentId)
    }
    function showDirectory(id) {
        panel.showDirectory(id)
        open()
    }
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(panel.creating ? 490 : panel.profileCard ? 398 : panel.focusedRoom ? 610 : 910,parent.width - 32)
    height: Math.min(panel.creating ? 565 : panel.profileCard ? panel.profileHeight : 600,parent.height - 32)
    padding: 0
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | (panel.profileCard ? Popup.CloseOnPressOutside : 0)
    background: PanelSurface {}
    contentItem: SpacePanel {
        id: panel
        controller: popup.controller
        roleName: Session.account.permissions?.role_name || ""
        allowGroups: !!Session.account.permissions?.can_group
        allowChannels: !!Session.account.permissions?.can_channel
        onEnterChat: space => popup.enterChat(space)
        onCloseRequested: popup.close()
    }
}
