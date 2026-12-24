import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet.Server
import "theme"
import "components"

Dialog {
    id: panel
    objectName: "databaseDialog"
    readonly property Theme theme: Theme {}
    property bool busy: false
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 510
    padding: 22
    title: qsTr("Server database")
    closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape
    background: PanelSurface { radius: panel.theme.radius; color: panel.theme.surface; border.color: panel.theme.border }
    onOpened: {
        const values = Admin.databaseSettings()
        engine.currentIndex = values.postgres ? 1 : 0
        host.text = values.host
        port.text = String(values.port)
        database.text = values.name
        user.text = values.user
        verify.checked = values.verifyTls
        status.text = ""
    }
    onClosed: password.clear()
    function run(action) {
        busy = true
        status.text = qsTr("Working…")
        Admin.databaseAction({postgres: engine.currentIndex === 1, host: host.text, port: Number(port.text),
            name: database.text, user: user.text, password: password.text, verifyTls: verify.checked}, action)
    }
    Connections {
        target: Admin
        function onDatabaseResult(success, message) {
            panel.busy = false
            status.text = message
            status.color = success ? panel.theme.success : panel.theme.danger
        }
    }
    contentItem: ColumnLayout {
        spacing: panel.theme.gap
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
            Field { id: password; echoMode: TextInput.Password; placeholderText: qsTr("Session only or use pgpass.conf"); Layout.fillWidth: true }
            Item {}
            Toggle { id: verify; text: qsTr("Verify TLS certificate and host") }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: panel.theme.textMuted
            text: engine.currentIndex === 1 ? qsTr("Initialize creates or updates the qtmeet schema in an existing database. SQLite records stay in their original database.") : qsTr("Use the local qtmeet.db file in the server data folder.")
        }
        Label { visible: Admin.running; text: qsTr("Stop the server to save or initialize."); color: panel.theme.textMuted }
        Label { id: status; visible: !!text; Layout.fillWidth: true; wrapMode: Text.Wrap }
        RowLayout {
            Layout.fillWidth: true
            ActionButton { visible: engine.currentIndex === 1; text: qsTr("Test"); onClicked: panel.run("test") }
            ActionButton { visible: engine.currentIndex === 1; enabled: !Admin.running; text: qsTr("Initialize"); onClicked: panel.run("initialize") }
            Item { Layout.fillWidth: true }
            ActionButton { text: qsTr("Close"); kind: "quiet"; onClicked: panel.close() }
            ActionButton { text: qsTr("Save"); enabled: !Admin.running; kind: "primary"; onClicked: panel.run("save") }
        }
    }
}
