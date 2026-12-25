import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "components"
import "theme"

ColumnLayout {
    id: page
    objectName: "userDirectory"
    readonly property Theme theme: Theme {}
    readonly property bool wide: width>=1010
    readonly property bool showRole: width>=816
    readonly property int actionWidth: wide ? 328 : 218
    readonly property int roleWidth: Math.max(118,Math.round(width*0.17))
    readonly property int statusWidth: Math.max(112,Math.round(width*0.14))
    readonly property int rateWidth: Math.max(84,Math.round(width*0.10))
    readonly property int online: bulk.rows.filter(p=>p.online).length
    signal accountRequested(var user)
    signal permissionsRequested(var user)
    signal passwordRequested(var user)
    signal messageRequested(var uid)
    signal usageRequested()
    spacing: 13

    function matches(user,filter,term) {
        if (filter===1 && !user.online || filter===2 && user.online || filter===3 && user.approved ||
            filter===4 && !user.restricted) return false
        if (!term) return true
        return [user.name,user.username,user.roleName].some(value=>String(value||"").toLowerCase().includes(term))
    }
    RowLayout {
        Layout.fillWidth: true; spacing: 12
        Field {
            id: search; objectName: "userSearch"
            Layout.fillWidth: true; implicitHeight: 42; glyph: "search"
            placeholderText: qsTr("Search name, @username or role")
            Keys.onEscapePressed: clear()
        }
        ChoiceBox {
            id: filter; objectName: "userFilter"
            Layout.preferredWidth: 150
            model: [qsTr("All users"),qsTr("Online"),qsTr("Offline"),qsTr("Pending"),qsTr("Restricted")]
        }
        ActionButton {
            text: qsTr("Network usage"); glyph: "transfer"
            objectName: "usersNetworkUsage"
            hint: qsTr("Choose which traffic counts toward the limit")
            onClicked: page.usageRequested()
        }
    }
    RowLayout {
        Layout.fillWidth: true; spacing: 8
        Label {
            text: bulk.rows.length===1 ? qsTr("1 user") : qsTr("%1 users").arg(bulk.rows.length)
            font.pixelSize: 16; font.weight: Font.DemiBold
        }
        Rectangle { width: 7; height: 7; radius: 4; color: page.online ? page.theme.success : page.theme.textDim; Layout.leftMargin: 9 }
        Label { text: qsTr("%1 online").arg(page.online); color: page.theme.textMuted }
        Item { Layout.fillWidth: true }
        Toggle {
            objectName: "autoAccept"
            text: qsTr("Auto-accept new users"); checked: Admin.autoAccept
            onToggled: Admin.autoAccept=checked
            ToolTip.visible: hovered
            ToolTip.text: checked ? qsTr("New users can sign in immediately.") : qsTr("New accounts need approval before sign-in.")
        }
    }
    component Heading: Label {
        font.pixelSize: 12; font.weight: Font.DemiBold; color: page.theme.textMuted
    }
    component Pill: Rectangle {
        id: pill
        required property string title
        required property color ink
        implicitWidth: pillLabel.implicitWidth+20; implicitHeight: 26; radius: 8
        color: Qt.alpha(ink,0.11)
        Label {
            id: pillLabel; anchors.centerIn: parent; text: pill.title
            font.weight: Font.DemiBold; font.pixelSize: 12; color: pill.ink
        }
    }
    Rectangle {
        Layout.fillWidth: true; Layout.fillHeight: true
        radius: 14; color: page.theme.surface; border.color: page.theme.border
        Rectangle {
            id: header
            height: 48
            anchors { top: parent.top; left: parent.left; right: parent.right; margins: 1 }
            topLeftRadius: 13; topRightRadius: 13
            color: bulk.selected.length ? page.theme.accentSoft : page.theme.surfaceAlt
            BulkUsers {
                id: bulk
                objectName: "bulkUsers"
                anchors { fill: parent; leftMargin: 16; rightMargin: 14 }
                readonly property string term: search.text.trim().toLowerCase().replace(/^@/,"")
                rows: Admin.onlineUsers.filter(user=>page.matches(user,filter.currentIndex,term))
            }
            RowLayout {
                visible: !bulk.selected.length && !bulk.feedback
                anchors { fill: parent; leftMargin: 10; rightMargin: 14 }
                spacing: 10
                Item { Layout.fillWidth: true }
                Heading { objectName: "usersRoleHeader"; visible: page.showRole; Layout.preferredWidth: page.roleWidth; text: qsTr("Role") }
                Heading { Layout.preferredWidth: page.statusWidth; text: qsTr("Status") }
                Heading {
                    Layout.preferredWidth: page.rateWidth
                    horizontalAlignment: Text.AlignHCenter; text: qsTr("Req / min")
                    HoverHandler { id: activityHover }
                    ToolTip.visible: activityHover.hovered
                    ToolTip.text: qsTr("Requests in the last minute, excluding media and file chunks")
                }
                Heading {
                    Layout.preferredWidth: page.actionWidth; Layout.fillWidth: false; Layout.minimumWidth: page.actionWidth; Layout.maximumWidth: page.actionWidth; horizontalAlignment: Text.AlignRight
                    rightPadding: 8; text: qsTr("Actions")
                }
            }
        }
        ListView {
            id: list
            objectName: "userRows"
            anchors { top: header.bottom; left: parent.left; right: parent.right; bottom: parent.bottom; margins: 1; bottomMargin: 7 }
            clip: true; boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ChatScrollBar {}
            // Rate and presence change often. Keep existing rows and menus alive.
            model: bulk.rows.length
            delegate: Rectangle {
                id: row
                required property int index
                readonly property var person: bulk.rows[index] || ({})
                readonly property string display: person.name || person.username || ""
                readonly property bool selected: bulk.selected.includes(person.id)
                readonly property bool restricted: !!person.restricted
                width: list.width; height: 66
                color: selected ? page.theme.accentSoft : over.hovered ? page.theme.surfaceHover : "transparent"
                HoverHandler { id: over }
                Rectangle {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                    height: 1; color: page.theme.border; visible: row.index<list.count-1
                }
                Rectangle {
                    visible: row.selected; width: 3; height: parent.height; color: page.theme.accent
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: point=>menu.openAt(row,point.position.x,point.position.y)
                }
                AppMenu {
                    id: menu
                    property var subject: ({})
                    objectName: "userMenu-"+row.person.id
                    function openAt(anchor,x,y) { subject=row.person; popup(anchor,x,y) }
                    AppMenuItem { glyph:"chat"; text:qsTr("Send message"); enabled:!!menu.subject.approved; onTriggered:page.messageRequested(menu.subject.id) }
                    AppMenuItem { glyph:"user"; text:qsTr("Manage account"); onTriggered:page.accountRequested(menu.subject) }
                    AppMenuItem { glyph:"lock"; text:qsTr("Edit permissions"); onTriggered:page.permissionsRequested(menu.subject) }
                    AppMenuItem { glyph:"refresh"; text:qsTr("Reset password"); onTriggered:page.passwordRequested(menu.subject) }
                    MenuSeparator {}
                    AppMenuItem { glyph:"check"; text:qsTr("Restore access"); enabled:!!menu.subject.restricted; onTriggered:Admin.moderate(menu.subject.id,0) }
                    AppMenuItem { glyph:"clock"; text:qsTr("Restrict for 6 hours"); onTriggered:Admin.moderate(menu.subject.id,6) }
                    AppMenuItem { glyph:"block"; text:qsTr("Block indefinitely"); destructive:true; enabled:menu.subject.until!==-1; onTriggered:Admin.moderate(menu.subject.id,-1) }
                }
                RowLayout {
                    anchors { fill: parent; leftMargin: 10; rightMargin: 14 }
                    spacing: 10
                    RowLayout {
                        Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 10
                        AppCheckBox {
                            objectName: "selectUser-"+row.person.id
                            Accessible.name: qsTr("Select %1").arg(row.display)
                            checked: row.selected; enabled: !bulk.busy
                            onClicked: bulk.toggle(row.person.id)
                        }
                        Avatar { name: row.display; seed: Number(row.person.id || 0); size: 39 }
                        ColumnLayout {
                            Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 3
                            Label {
                                Layout.fillWidth: true; textFormat: Text.PlainText; elide: Text.ElideRight
                                font.weight: Font.DemiBold; font.pixelSize: 14; text: row.display
                            }
                            Label {
                                Layout.fillWidth: true; textFormat: Text.PlainText; elide: Text.ElideRight
                                font.pixelSize: 12; color: page.theme.textMuted
                                text: "@"+(row.person.username||"")+(!page.showRole && row.person.roleName ? "   ·   "+row.person.roleName : "")
                            }
                            HoverHandler { cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: page.accountRequested(row.person) }
                        }
                    }
                    Label {
                        visible: page.showRole; objectName:"userRole-"+row.index
                        Layout.preferredWidth: page.roleWidth; text: row.person.roleName || "—"
                        font.pixelSize: 13; color: row.person.roleName ? page.theme.accent : page.theme.textDim
                        textFormat: Text.PlainText; elide: Text.ElideRight
                    }
                    Item {
                        Layout.preferredWidth: page.statusWidth; implicitHeight: 26
                        Pill {
                            title: row.restricted ? (row.person.until<0 ? qsTr("Blocked") : qsTr("Restricted")) :
                                   !row.person.approved ? qsTr("Pending") : row.person.online ? qsTr("Online") : qsTr("Offline")
                            ink: row.restricted ? page.theme.danger : !row.person.approved ? page.theme.accent :
                                 row.person.online ? page.theme.success : page.theme.textMuted
                            HoverHandler { id: statusHover }
                            ToolTip.visible: statusHover.hovered && row.restricted && row.person.until>0
                            ToolTip.text: qsTr("Restricted until %1").arg(Qt.formatDateTime(new Date(Number(row.person.until||0)),"MMM d, hh:mm"))
                        }
                    }
                    Label {
                        Layout.preferredWidth: page.rateWidth; horizontalAlignment: Text.AlignHCenter
                        text: row.person.rate||0; color: page.theme.textMuted
                    }
                    RowLayout {
                        Layout.preferredWidth: page.actionWidth; Layout.fillWidth: false; Layout.minimumWidth: page.actionWidth; Layout.maximumWidth: page.actionWidth; spacing: 6
                        Item { Layout.fillWidth: true }
                        ActionButton {
                            visible: !row.person.approved; implicitHeight: 34
                            text: qsTr("Approve"); kind: "primary"
                            onClicked: Admin.approveUser(row.person.id)
                        }
                        ActionButton {
                            visible: !!row.person.approved; implicitHeight: 34
                            glyph:"chat"; kind:"quiet"; hint:qsTr("Send message")
                            onClicked: page.messageRequested(row.person.id)
                        }
                        ActionButton {
                            objectName: "manageUser-"+row.person.id
                            implicitHeight: 34; text: row.person.approved || page.wide ? qsTr("Account") : ""
                            glyph: text ? "" : "user"; kind: "selected"; hint: qsTr("Manage account")
                            onClicked: page.accountRequested(row.person)
                        }
                        ActionButton {
                            objectName: "permissions-"+row.person.id
                            implicitHeight: 34; text: page.wide ? qsTr("Permissions") : ""
                            glyph: page.wide ? "" : "lock"; hint: qsTr("Edit permissions")
                            onClicked: page.permissionsRequested(row.person)
                        }
                        ActionButton {
                            glyph: "more"; hint: qsTr("More actions and access"); kind:"quiet"; implicitHeight: 34
                            onClicked: menu.openAt(this,0,height+4)
                        }
                    }
                }
            }
        }
        Label {
            visible: !list.count; anchors.centerIn: parent; color: page.theme.textMuted
            text: !Admin.running ? qsTr("Start the server to load the user directory.") :
                  Admin.onlineUsers.length ? qsTr("No users match your filters.") : qsTr("No registered users yet.")
        }
    }
}
