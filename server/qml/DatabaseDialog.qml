import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "theme"
import "components"

AppDialog {
    id: panel
    objectName: "databaseDialog"
    readonly property Theme theme: Theme {}
    property bool busy: false
    modal: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(554, Overlay.overlay.width-32)
    property var saved: ({})
    readonly property bool reusable: saved.hasPassword===true && saved.host===host.text.trim()
        && saved.name===database.text.trim() && saved.user===user.text.trim()
        && saved.port===Number(port.text) && saved.verifyTls===verify.checked
    header: Label {
        text: panel.title
        leftPadding: 22; topPadding: 20
        font.pixelSize: 19; font.weight: Font.DemiBold
        color: panel.theme.text
    }
    padding: 22
    title: qsTr("Server database")
    closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape
    background: PanelSurface { radius: panel.theme.radius; color: panel.theme.surface; border.color: panel.theme.border }
    onOpened: {
        const values = Admin.databaseSettings()
        saved = values
        forget.checked=false
        engine.currentIndex = values.postgres ? 1 : 0
        host.text = values.host
        port.text = String(values.port)
        database.text = values.name
        user.text = values.user
        verify.checked = values.verifyTls
        status.text = ""
        scroll.contentItem.contentY=0
    }
    onClosed: password.clear()
    function run(action) {
        busy = true
        status.text = qsTr("Working…")
        Admin.databaseAction({postgres: engine.currentIndex === 1, host: host.text, port: Number(port.text),
            name: database.text, user: user.text, password: password.text, forget: forget.checked && reusable, verifyTls: verify.checked}, action)
    }
    Connections {
        target: Admin
        function onDatabaseResult(success, message) {
            panel.busy = false
            panel.saved = Admin.databaseSettings()
            status.text = message
            status.color = success ? panel.theme.success : panel.theme.danger
            Qt.callLater(function(){scroll.contentItem.contentY=Math.max(0,scroll.contentHeight-scroll.height)})
        }
    }
    height: Math.min(Overlay.overlay.height-28,header.implicitHeight+form.implicitHeight+footer.implicitHeight+2*(padding+spacing))
    contentItem: ScrollView {
        id:scroll
        clip:true
        contentWidth:availableWidth
        ScrollBar.horizontal.policy:ScrollBar.AlwaysOff
        ScrollBar.vertical.policy:contentHeight>height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        ColumnLayout {
            id:form
            width:scroll.availableWidth-(scroll.contentHeight>scroll.height ? 12 : 0)
            spacing: panel.theme.gapSm
            enabled: !panel.busy
            ChoiceBox {
                id: engine
                objectName: "databaseEngine"
                Layout.fillWidth: true
                model: ["SQLite", "PostgreSQL"]
            }
            GridLayout {
                visible: engine.currentIndex === 1
                Layout.fillWidth: true
                columns: 2
                columnSpacing: panel.theme.gap
                rowSpacing: panel.theme.gapSm
                Label { text: qsTr("Server") }
                RowLayout {
                    Field { id: host; placeholderText: qsTr("Host"); Layout.fillWidth: true }
                    Field { id: port; placeholderText: qsTr("Port"); Layout.preferredWidth: 90; validator: IntValidator { bottom: 1; top: 65535 } }
                }
                Label { text: qsTr("Database") }
                Field { id: database; Layout.fillWidth: true }
                Label { text: qsTr("User") }
                Field { id: user; Layout.fillWidth: true }
                Label { text: qsTr("Password") }
                Field {
                    id: password; objectName: "databasePassword"
                    enabled: !forget.checked || !panel.reusable
                    echoMode: TextInput.Password
                    placeholderText: panel.reusable && !forget.checked ? qsTr("Leave blank to keep saved password") : qsTr("Password or leave blank for pgpass.conf")
                    Layout.fillWidth: true
                }
                Item { visible: panel.reusable }
                Toggle { id: forget; visible: panel.reusable; text: qsTr("Forget saved password on Save") }
                Item {}
                Toggle { id: verify; text: qsTr("Verify TLS certificate and host") }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: panel.theme.textMuted
                text: engine.currentIndex === 1 ? qsTr("Start upgrades the qtmeet schema automatically. Back up PostgreSQL first. Switching engines does not copy records.") : qsTr("Start upgrades qtmeet.db automatically. The server saves a copy in the backups folder before each upgrade.")
            }
            Label { Layout.fillWidth:true; wrapMode:Text.Wrap; visible: Admin.running; text: qsTr("Stop the server to change or migrate storage."); color: panel.theme.textMuted }
            Label { id: status; visible: !!text; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; font.pixelSize:12 }
        }
    }
    footer: Item {
        implicitHeight:62
        enabled: !panel.busy
        RowLayout {
            anchors.left:parent.left; anchors.right:parent.right; anchors.margins:22
            spacing:6
            ActionButton { visible:engine.currentIndex===1; text:qsTr("Test"); onClicked:panel.run("test") }
            ActionButton {
                objectName:"upgradeDatabase"; enabled:!Admin.running
                text:panel.width<500 ? qsTr("Migrate") : qsTr("Set up or migrate")
                onClicked:panel.run("initialize")
            }
            Item { Layout.fillWidth:true }
            ActionButton { text:qsTr("Close"); kind:"quiet"; onClicked:panel.close() }
            ActionButton { text:qsTr("Save"); enabled:!Admin.running; kind:"primary"; onClicked:panel.run("save") }
        }
    }
}
