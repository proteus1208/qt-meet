import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme"

ColumnLayout {
    id: root
    required property var controller
    required property string title
    property bool multi: false
    property var roomId: 0
    property alias text: field.text
    readonly property Theme theme: Theme {}
    property int ticket: -1
    property string problem
    property bool checked: false
    readonly property bool valid: checked && !problem
    readonly property string input: JSON.stringify([visible,title,text,roomId])
    function clear() { field.clear() }
    onInputChanged: {
        checked=false
        ticket=-1
        problem=""
        delay.stop()
        if (!visible || !title.trim()) return
        if (text && !/^@?[a-zA-Z][a-zA-Z0-9_]{2,31}$/.test(text.trim())) {
            problem=qsTr("Use 3–32 letters, digits or underscores. Start with a letter.")
            return
        }
        delay.restart()
    }
    Timer {
        id: delay; interval:240
        onTriggered: if (root.visible && root.controller.checkIdentity)
            root.ticket=root.controller.checkIdentity(root.title.trim(),field.text.trim(),root.roomId||0,root.multi)
    }
    Connections {
        target:root.controller; ignoreUnknownSignals:true
        function onIdentityChecked(ticket,problem) {
            if (root.ticket!==ticket) return
            root.problem=problem
            root.checked=true
        }
    }
    spacing:4
    Field { id:field; Layout.fillWidth:true; maximumLength:33; placeholderText:qsTr("@id (optional)") }
    Label {
        Layout.fillWidth:true; wrapMode:Text.Wrap; font.pixelSize:12
        color:root.problem ? root.theme.danger : root.valid ? root.theme.success : root.theme.textMuted
        text:root.problem || (!root.title.trim() ? qsTr("Choose a unique name and an optional public ID.")
              : !root.checked ? qsTr("Checking availability…") : field.text ? qsTr("Name and ID available") : qsTr("Name available"))
    }
}
