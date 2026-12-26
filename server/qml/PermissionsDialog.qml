import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "theme"
import "components"
import "components/Emoji.js" as Emoji
import QtMeet

AppDialog {
    id: dialog
    objectName: "permissionsDialog"
    readonly property Theme theme: Theme {}
    property var person: ({})
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(448,parent.width - 32)
    modal: true
    padding: 22
    background: PanelSurface {}
    function edit(account) {
        person = account
        role.text = account.roleName || ""
        manager.checked = !!account.isAdmin
        groups.checked = account.canGroup
        channels.checked = account.canChannel
        failed.visible = false
        open()
        role.forceActiveFocus()
    }
    Connections {
        target: Admin
        function onRunningChanged() { if (!Admin.running) dialog.close() }
    }
    contentItem: ColumnLayout {
        spacing: 14
        RowLayout {
            Layout.fillWidth: true
            Glyph { name: "lock"; size: 22; color: dialog.theme.accent }
            Label { text: qsTr("Permissions"); color: dialog.theme.text; font.pixelSize: 21; font.bold: true }
            Item { Layout.fillWidth: true }
            ActionButton { glyph: "close"; implicitHeight: 32; kind: "quiet"; hint: qsTr("Close"); onClicked: dialog.close() }
        }
        Label {
            Layout.fillWidth: true
            text: (dialog.person.name || "") + "   @" + (dialog.person.username || "")
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: dialog.theme.textMuted
        }
        Label {
            Layout.fillWidth:true; elide:Text.ElideRight; textFormat:Text.PlainText
            visible:!!dialog.person.organization; text:dialog.person.organization || ""; color:dialog.theme.textMuted
        }
        Label { text: qsTr("Role name"); font.weight: Font.DemiBold; color: dialog.theme.text }
        RowLayout {
            Layout.fillWidth: true
            z: 3
            Field {
                id: role
                objectName: "roleName"
                Layout.fillWidth: true
                Layout.minimumWidth: 80
                maximumLength: 40
                placeholderText: qsTr("No public role")
                Accessible.name: qsTr("Role name")
                onTextChanged: if (completions) completions.update()
                onCursorPositionChanged: if (completions) completions.update()
                onActiveFocusChanged: if (completions) completions.update()
                Keys.onPressed: event => {
                    if (Emoji.copySelection(event,role,Shell) || completions.key(event)) return
                    Emoji.pasteCodes(event,role,Shell,[])
                }
                Completions {
                    id: completions
                    editor: role; allowPeople: false
                    width: parent.width; y: parent.height+4
                }
            }
            ActionButton {
                glyph: "emoji"; kind: "secondary"; hint: qsTr("Insert emoji")
                objectName: "roleEmoji"
                onClicked: { symbols.position=role.cursorPosition; symbols.open() }
                EmojiPicker {
                    id: symbols
                    parent: Overlay.overlay
                    anchors.centerIn: parent
                    property int position
                    onPicked: symbol => {
                        role.insert(position,symbol)
                        role.cursorPosition=Math.min(role.length,position+symbol.length)
                        role.forceActiveFocus()
                    }
                }
            }
            ActionButton {
                glyph: "copy"; hint: qsTr("Copy role as text")
                enabled: role.length>0
                onClicked: Shell.copyText(Emoji.portable(role.text))
            }
        }
        Toggle { id: manager; text: qsTr("Admin · Publish in Admin news") }
        Toggle { id: groups; objectName: "allowGroups"; text: qsTr("Create groups") }
        Toggle { id: channels; objectName: "allowChannels"; text: qsTr("Create channels") }
        Label {
            Layout.fillWidth: true
            text: qsTr("Changes apply to this account only. Existing groups, channels and ownership stay the same.")
            wrapMode: Text.Wrap
            font.pixelSize: 13
            color: dialog.theme.textMuted
        }
        Label { id: failed; visible: false; text: qsTr("Permissions could not be saved."); color: dialog.theme.danger }
        RowLayout {
            Item { Layout.fillWidth: true }
            ActionButton { text: qsTr("Cancel"); kind: "quiet"; onClicked: dialog.close() }
            ActionButton {
                objectName: "savePermissions"
                text: qsTr("Save permissions")
                kind: "primary"
                enabled: Admin.running
                onClicked: {
                    if (Admin.savePermissions(dialog.person.id,Emoji.expand(role.text,[]),groups.checked,channels.checked,manager.checked)) dialog.close()
                    else failed.visible = true
                }
            }
        }
    }
}
