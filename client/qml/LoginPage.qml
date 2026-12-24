import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "theme"
import "components"

Item {
    id: page
    objectName: "login"
    readonly property Theme theme: Theme {}
    property bool registerMode: false
    property string error: Session.errorString
    readonly property bool savedMatch: !registerMode && !!Session.savedUsername
                                      && Session.matchesSaved(host.text, Number(port.text), user.text)
    readonly property bool useSaved: savedMatch && remember.checked && !password.text.length
    readonly property bool waiting: Session.retrySeconds > 0
    Component.onCompleted: {
        host.text = Session.serverHost
        port.text = String(Session.serverPort)
        user.text = Session.savedUsername
        remember.checked = !!Session.savedUsername
        automatic.checked = Session.autoLogin
    }
    function edited() {
        if (waiting) Session.cancelLogin()
        error = ""
    }
    function submit() {
        if (Session.busy)
            return
        if (waiting) {
            Session.retryNow()
            return
        }
        if (!host.text.trim() || !port.acceptableInput || !Number.isInteger(Number(port.text)) || !user.text.trim() || (!password.text && !useSaved)) {
            const target = !host.text.trim() ? host : !port.acceptableInput || !Number.isInteger(Number(port.text)) ? port : !user.text.trim() ? user : password
            target.forceActiveFocus()
            error = target === port ? qsTr("Enter a port from 1 to 65535.") : qsTr("Enter a server, username and password.")
            return
        }
        error = ""
        Session.serverHost = host.text.trim()
        Session.serverPort = Number(port.text)
        if (registerMode)
            Session.registerUser(user.text.trim(), display.text.trim(), password.text)
        else
            Session.signIn(user.text.trim(), password.text, remember.checked, automatic.checked, useSaved)
    }
    Connections {
        target: Session
        function onErrorChanged() { page.error = Session.errorString }
        function onSavedLoginChanged() {
            if (!Session.savedUsername) automatic.checked = false
        }
    }

    Item {
        id: art
        visible: page.width >= 825
        width: visible ? parent.width * 0.48 : 0
        height: parent.height
        clip: true
        Image {
            anchors.fill: parent
            source: "theme/Dusk.svg"
            fillMode: Image.PreserveAspectCrop
            sourceSize.width: Math.max(900, parent.width)
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.59; color: "transparent" }
                GradientStop { position: 1; color: "#f10e1025" }
            }
        }
        Brand {
            visible: Qt.platform.os !== "windows"
            wordmark: "white"
            x: parent.width * 0.085
            y: parent.height * 0.067
        }
        Column {
            x: parent.width * 0.085
            anchors.bottom: parent.bottom
            anchors.bottomMargin: parent.height * 0.078
            spacing: page.theme.gap
            Text {
                font.family: Qt.platform.os === "windows" ? "Segoe UI" : Qt.application.font.family
                font.pixelSize: Math.min(50, art.width * 0.079)
                font.weight: Font.DemiBold
                font.letterSpacing: -1.3
                color: "white"
                text: qsTr("Meet on your\nown network.")
                lineHeight: 0.97
            }
            Text {
                font.family: Qt.platform.os === "windows" ? "Segoe UI" : Qt.application.font.family
                font.pixelSize: 16
                color: "#dbdaef"
                text: qsTr("Chat, call, and share files with your team.")
            }
        }
    }

    component LoginOption: CheckBox {
        id: option
        spacing: page.theme.gapSm
        leftPadding: 0
        rightPadding: 0
        indicator: Rectangle {
            implicitHeight: 20
            implicitWidth: 20
            y: Math.round((option.height - height) / 2)
            radius: 6
            color: option.checked ? page.theme.primary : page.theme.surface
            border.color: option.visualFocus || option.hovered ? page.theme.accent
                          : option.checked ? page.theme.primary : page.theme.textDim
            border.width: option.visualFocus ? 2 : 1
            Behavior on color { ColorAnimation { duration: 110 } }
            Glyph {
                anchors.centerIn: parent
                visible: option.checked
                name: "check"
                size: 15
                color: "white"
            }
        }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }

    component Caption: Label {
        color: page.theme.textMuted
        font.pixelSize: 13
        font.weight: Font.DemiBold
        Layout.topMargin: page.height < 700 ? 4 : 10
    }

    ColumnLayout {
        id: form
        width: Math.min(380, page.width - art.width - 88)
        x: Math.round(art.width + (page.width - art.width - width) / 2)
        anchors.verticalCenter: parent.verticalCenter
        spacing: page.height < 700 ? 6 : 9
        Label {
            text: page.registerMode ? qsTr("Create account") : qsTr("Welcome back")
            font.pixelSize: 34
            font.letterSpacing: -0.9
            font.weight: Font.DemiBold
            color: page.theme.text
        }
        Label {
            Layout.bottomMargin: page.height < 700 ? 3 : 13
            text: page.registerMode ? qsTr("Register on your QtMeet server.") : qsTr("Sign in to your QtMeet server.")
            font.pixelSize: 15
            color: page.theme.textMuted
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: page.theme.gap
            ColumnLayout {
                spacing: form.spacing
                Caption { text: qsTr("Server address") }
                Field {
                    id: host
                    objectName: "host"
                    Layout.fillWidth: true
                    glyph: "server"
                    onTextEdited: page.edited()
                    placeholderText: qsTr("Host or IP address")
                    enabled: !Session.busy
                    onAccepted: port.forceActiveFocus()
                }
            }
            ColumnLayout {
                spacing: form.spacing
                Caption { text: qsTr("Port") }
                Field {
                    id: port
                    objectName: "port"
                    Layout.preferredWidth: 86
                    onTextEdited: page.edited()
                    validator: IntValidator { bottom: 1; top: 65535; locale: "C" }
                    maximumLength: 5
                    enabled: !Session.busy
                    onAccepted: user.forceActiveFocus()
                }
            }
        }
        Caption { text: qsTr("Username") }
        Field {
            id: user
            objectName: "username"
            onTextEdited: page.edited()
            glyph: "user"
            Layout.fillWidth: true
            placeholderText: qsTr("Enter your username")
            enabled: !Session.busy
            onAccepted: page.registerMode ? display.forceActiveFocus() : password.forceActiveFocus()
            Component.onCompleted: forceActiveFocus()
        }
        Caption { visible: page.registerMode; text: qsTr("Display name (optional)") }
        Field {
            id: display
            objectName: "displayName"
            Layout.fillWidth: true
            visible: page.registerMode
            placeholderText: qsTr("How others see you")
            enabled: !Session.busy
            onAccepted: password.forceActiveFocus()
        }
        Caption { text: qsTr("Password") }
        Field {
            id: password
            objectName: "password"
            onTextEdited: page.edited()
            glyph: "lock"
            Layout.fillWidth: true
            echoMode: reveal.checked ? TextInput.Normal : TextInput.Password
            placeholderText: page.useSaved ? qsTr("••••••••   Saved password")
                             : page.registerMode ? qsTr("Choose a password") : qsTr("Enter your password")
            rightPadding: 48
            enabled: !Session.busy
            onAccepted: page.submit()
            ActionButton {
                id: reveal
                visible: !page.useSaved
                anchors.right: parent.right
                anchors.rightMargin: 5
                anchors.verticalCenter: parent.verticalCenter
                checkable: true
                implicitHeight: 36
                kind: checked ? "selected" : "quiet"
                glyph: "eye"
                hint: checked ? qsTr("Hide password") : qsTr("Show password")
                onClicked: password.forceActiveFocus()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: !page.registerMode
            spacing: 10
            LoginOption {
                id: remember
                objectName: "rememberLogin"
                enabled: Session.canRemember && !Session.busy
                text: qsTr("Save login")
                Accessible.description: qsTr("Remember username and password on this device")
                ToolTip.visible: hovered
                ToolTip.text: Session.canRemember ? qsTr("Save username and password on this device")
                                                  : qsTr("Secure storage is unavailable")
                onToggled: {
                    page.edited()
                    if (!checked) {
                        if (Session.savedUsername && !Session.forgetLogin()) {
                            checked = true
                            return
                        }
                        automatic.checked = false
                    }
                }
            }
            Item { Layout.fillWidth: true }
            LoginOption {
                id: automatic
                objectName: "autoLogin"
                text: qsTr("Auto sign-in")
                enabled: Session.canRemember && !Session.busy
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Sign in when QtMeet opens")
                onToggled: {
                    page.edited()
                    if (checked) remember.checked = true
                    if (page.savedMatch && !password.text && !Session.changeAutoLogin(checked))
                        checked = Session.autoLogin
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: !!text
            color: page.theme.danger
            text: page.error
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: page.height < 700 ? 2 : 8
            spacing: 10
            ActionButton {
                objectName: "submit"
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                enabled: !Session.busy
                kind: "primary"
                text: Session.busy ? qsTr("Connecting…") : page.waiting ? qsTr("Retry now  ·  %1s").arg(Session.retrySeconds)
                      : page.registerMode ? qsTr("Create account") : qsTr("Sign in")
                glyph: Session.busy ? "" : page.waiting ? "refresh" : "arrow"
                trailing: true
                onClicked: page.submit()
            }
            ActionButton {
                objectName: "stopRetry"
                visible: page.waiting || (Session.busy && !page.registerMode)
                text: qsTr("Cancel")
                Layout.preferredHeight: 48
                onClicked: Session.cancelLogin()
            }
        }
        Row {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: page.height < 700 ? 0 : 6
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: page.registerMode ? qsTr("Already registered?") : qsTr("New to QtMeet?")
                color: page.theme.textMuted
            }
            ActionButton {
                objectName: "switchMode"
                enabled: !Session.busy
                kind: "quiet"
                text: page.registerMode ? qsTr("Sign in") : qsTr("Create account")
                ink: page.theme.accent
                onClicked: {
                    Session.cancelLogin()
                    page.registerMode = !page.registerMode
                    password.clear()
                    user.text = page.registerMode ? "" : Session.savedUsername
                    page.error = ""
                    reveal.checked = false
                    user.forceActiveFocus()
                }
            }
        }
    }
}
