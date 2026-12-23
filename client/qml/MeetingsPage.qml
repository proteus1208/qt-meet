import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "components"
import "theme"

Item {
    id: root
    readonly property Theme theme: Theme {}
    ColumnLayout {
        width: Math.min(840, parent.width - 72)
        height: Math.min(620, parent.height - 70)
        anchors.centerIn: parent
        spacing: 26
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            Image {
                anchors.fill: parent
                source: "theme/Dusk.svg"
                fillMode: Image.PreserveAspectCrop
            }
            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: "#ee171830" }
                    GradientStop { position: 0.76; color: "transparent" }
                }
            }
            Column {
                x: 36
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                Label { text: qsTr("Meetings"); font.pixelSize: 36; font.weight: Font.DemiBold; color: "white" }
                Label { text: qsTr("Start a room or join your team by code."); color: "#efebff"; font.pixelSize: 16 }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 24
            MeetingForm { Layout.fillWidth: true }
            MeetingForm { Layout.fillWidth: true; joining: true }
        }
        Label {
            Layout.alignment: Qt.AlignHCenter
            color: root.theme.textMuted
            text: Call.joining ? qsTr("Connecting to the meeting…") : qsTr("Choose your microphone and camera settings before entering.")
        }
    }
    component MeetingForm: Rectangle {
        id: form
        property bool joining: false
        property string requestedCode
        readonly property bool waiting: joining && retry.seconds > 0
        function stopRetry() {
            requestedCode = ""
            retry.reset()
        }
        function requestJoin() {
            if (!visible || !requestedCode || !Session.loggedIn || Call.state !== 0 || Call.joining) {
                stopRetry()
                return
            }
            Call.joinMeeting(requestedCode, mic.enabled && mic.checked, camera.enabled && camera.checked)
        }
        onVisibleChanged: if (!visible) stopRetry()
        RetryCountdown {
            id: retry
            onElapsed: form.requestJoin()
        }
        Connections {
            target: Call
            enabled: form.joining
            function onStateChanged() { if (Call.state !== 0) form.stopRetry() }
            function onMeetingJoinFailed(code) {
                if (form.visible && form.requestedCode === code) retry.schedule()
            }
        }
        implicitWidth: 310
        implicitHeight: column.implicitHeight + 46
        radius: root.theme.radius
        color: root.theme.surface
        border.color: root.theme.border
        ColumnLayout {
            id: column
            anchors.fill: parent
            anchors.margins: 23
            spacing: 14
            Label {
                text: form.joining ? qsTr("Meeting code") : qsTr("Meeting name")
                font.pixelSize: 17
                font.weight: Font.DemiBold
            }
            Field {
                id: field
                objectName: form.joining ? "meetingCode" : "meetingName"
                onTextEdited: form.stopRetry()
                Layout.fillWidth: true
                placeholderText: form.joining ? "ABCD-EFGH" : qsTr("Team sync")
                maximumLength: form.joining ? 16 : 120
                onAccepted: if (start.enabled) start.click()
            }
            RowLayout {
                spacing: 2
                ActionButton {
                    id: mic
                    onToggled: form.stopRetry()
                    checkable: true
                    enabled: Call.hasMicrophone
                    kind: checked ? "selected" : "quiet"
                    glyph: "mic"
                    text: checked ? qsTr("Mic on") : qsTr("Muted")
                    hint: enabled ? qsTr("Toggle microphone") : qsTr("No microphone detected")
                }
                ActionButton {
                    id: camera
                    onToggled: form.stopRetry()
                    checkable: true
                    enabled: Call.videoDevices.length > 0
                    kind: checked ? "selected" : "quiet"
                    glyph: "video"
                    text: checked ? qsTr("Camera on") : qsTr("Camera off")
                    hint: enabled ? qsTr("Toggle camera") : qsTr("No camera detected")
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                ActionButton {
                    id: start
                    objectName: form.joining ? "joinMeeting" : "newMeeting"
                    Layout.fillWidth: true
                    glyph: form.waiting ? "refresh" : form.joining ? "arrow" : "video"
                    kind: form.joining ? "secondary" : "primary"
                    text: form.waiting ? qsTr("Retry now  ·  %1s").arg(retry.seconds)
                          : form.joining ? qsTr("Join meeting") : qsTr("New meeting")
                    enabled: !Call.joining && Call.state === 0 && (!form.joining || !!field.text.trim())
                    onClicked: {
                        if (form.joining) {
                            if (form.waiting) retry.skip()
                            else retry.reset()
                            const raw = field.text.replace(/[\s-]/g, "").toUpperCase()
                            form.requestedCode = raw.length === 8 ? raw.slice(0,4) + "-" + raw.slice(4) : field.text.trim()
                            form.requestJoin()
                        } else {
                            Call.createMeeting(field.text.trim() || qsTr("Team sync"),
                                               camera.enabled && camera.checked, mic.enabled && mic.checked)
                        }
                    }
                }
                ActionButton {
                    visible: form.waiting
                    objectName: form.joining ? "cancelMeetingRetry" : ""
                    text: qsTr("Cancel")
                    onClicked: form.stopRetry()
                }
            }
        }
    }
}
