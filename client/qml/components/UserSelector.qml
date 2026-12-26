import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme"

ColumnLayout {
    id: root
    required property var controller
    property bool multiple:true
    property var selected:[]
    property var exclude:[]
    property int ticket:-1
    readonly property var usernames:selected.map(u=>u.username)
    readonly property string text:usernames[0] || ""
    readonly property Theme theme:Theme {}
    readonly property bool complete:!search.text.trim()
    function clear() { selected=[]; search.clear(); options.close() }
    function focusSearch() { search.forceActiveFocus() }
    function pick(user) {
        if (!user) return
        selected=multiple ? selected.concat([user]) : [user]
        search.clear()
        options.close()
        if (multiple) focusSearch()
    }
    Field {
        id:search; objectName:root.objectName+"Search"; glyph:"search"; Layout.fillWidth:true; implicitHeight:40
        placeholderText:qsTr("Find people by name or @username")
        maximumLength:80
        onTextChanged:{
            root.ticket=-1
            delay.stop()
            options.close()
            if (text.trim()) delay.restart()
        }
        Keys.onDownPressed:choices.incrementCurrentIndex()
        Keys.onUpPressed:choices.decrementCurrentIndex()
        Keys.onEscapePressed:options.close()
        onAccepted: if (options.visible) root.pick(choices.model[choices.currentIndex])
    }
    Timer {
        id:delay; interval:190
        onTriggered: if (root.visible && root.controller.findInvitees)
            root.ticket=root.controller.findInvitees(search.text.trim().replace(/^@/,""))
    }
    Connections {
        target:root.controller; ignoreUnknownSignals:true
        function onInviteesFound(ticket,users) {
            if (root.ticket!==ticket || !root.visible || !search.activeFocus) return
            choices.model=users.filter(u=>!root.usernames.includes(u.username) && !root.exclude.some(p=>p.id===u.id))
            choices.currentIndex=0
            options.open()
        }
    }
    Popup {
        id:options; parent:search; width:search.width; padding:5; focus:false; margins:8
        height:Math.max(54,Math.min(210,choices.count*48+10))
        y:visible && Overlay.overlay && search.mapToItem(Overlay.overlay,0,search.height).y+height+8>Overlay.overlay.height ? -height-4 : search.height+4
        background:PanelSurface {}
        contentItem:ListView {
            id:choices; objectName:root.objectName+"Results"; clip:true; model:[]
            Label { anchors.centerIn:parent; visible:!choices.count; text:qsTr("No matching accounts"); color:root.theme.textMuted }
            ScrollBar.vertical:ChatScrollBar {}
            delegate:ItemDelegate {
                required property var modelData
                width:choices.width; height:48
                background:Rectangle {radius:8; color:parent.hovered || parent.ListView.isCurrentItem ? root.theme.accentSoft : "transparent"}
                contentItem:RowLayout {
                    Avatar { size:31; userId:modelData.id; seed:modelData.id; name:modelData.name }
                    Label { Layout.fillWidth:true; textFormat:Text.PlainText; text:modelData.name+"   @"+modelData.username; elide:Text.ElideRight }
                }
                onClicked:root.pick(modelData)
            }
        }
    }
    ListView {
        id:chips; visible:count>0; Layout.fillWidth:true; implicitHeight:32
        orientation:ListView.Horizontal; clip:true; spacing:5; model:root.selected
        onCountChanged:positionViewAtEnd()
        delegate:ActionButton {
            required property int index
            required property var modelData
            implicitHeight:31; glyph:"close"; text:"@"+modelData.username; kind:"selected"
            onClicked:root.selected=root.selected.filter((u,i)=>i!==index)
        }
    }
}
