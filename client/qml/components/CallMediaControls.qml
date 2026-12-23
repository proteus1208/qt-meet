import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "../theme"

Rectangle {
    id: root
    property bool watchMode: false
    property bool chatOpen: false
    property string leaveText: qsTr("Hang up")
    signal leaveRequested()
    signal chatRequested()
    readonly property Theme theme: Theme {}
    width: bar.implicitWidth + 24
    height: 70
    radius: 20
    color: theme.surface
    border.color: theme.border
    RowLayout {
        id: bar
        anchors.centerIn: parent
        spacing: 9
        ActionButton {
            visible: !root.watchMode
            enabled: Call.hasMicrophone
            glyph: "mic"
            text: Call.micEnabled ? qsTr("Mic on") : qsTr("Muted")
            ink: Call.micEnabled ? theme.text : theme.danger
            hint: !enabled ? qsTr("No microphone detected") : Call.micEnabled ? qsTr("Mute microphone") : qsTr("Unmute microphone")
            onClicked: Call.micEnabled = !Call.micEnabled
        }
        ActionButton {
            visible: !root.watchMode
            enabled: !Call.screenSharing && Call.videoDevices.length > 0
            glyph: "video"
            text: Call.cameraEnabled ? qsTr("Camera on") : qsTr("Camera off")
            hint: !Call.videoDevices.length ? qsTr("No camera detected") : qsTr("Toggle camera")
            ink: Call.cameraEnabled ? theme.text : theme.danger
            onClicked: Call.cameraEnabled = !Call.cameraEnabled
        }
        ActionButton {
            visible: !root.watchMode
            glyph: "screen"
            kind: Call.screenSharing ? "selected" : "secondary"
            text: Call.screenSharing ? qsTr("Stop sharing") : qsTr("Share screen")
            onClicked: Call.screenSharing = !Call.screenSharing
        }
        ActionButton {
            glyph: "speaker"
            ink: Call.speakerEnabled ? theme.text : theme.danger
            hint: Call.speakerEnabled ? qsTr("Mute speaker") : qsTr("Unmute speaker")
            onClicked: Call.speakerEnabled = !Call.speakerEnabled
        }
        ActionButton {
            objectName: "showQuality"
            glyph: "signal"
            ink: qualityPanel.tone
            kind: qualityPanel.opened ? "selected" : "secondary"
            hint: qsTr("Connection quality · %1").arg(qualityPanel.stateLabel)
            text: root.watchMode ? qsTr("Quality") : ""
            onClicked: qualityPanel.open()
        }
        ActionButton {
            glyph: "settings"
            hint: qsTr("Media settings")
            onClicked: devices.open()
        }
        ActionButton {
            objectName: "toggleChat"
            visible: !root.watchMode
            glyph: "chat"
            kind: root.chatOpen ? "selected" : "secondary"
            text: qsTr("Chat")
            onClicked: root.chatRequested()
            Rectangle {
                objectName: "chatBadge"
                visible: Chat.activeUnread > 0 && !root.chatOpen
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: -6
                height: 21
                width: Math.max(height, count.implicitWidth + 12)
                radius: 11
                color: "#da3657"
                Label {
                    id: count
                    anchors.centerIn: parent
                    color: "white"
                    font.bold: true
                    font.pixelSize: 12
                    text: Chat.activeUnread > 99 ? "99+" : Chat.activeUnread
                }
            }
        }
        ActionButton {
            glyph: "exit"
            text: root.leaveText
            kind: "danger"
            onClicked: root.leaveRequested()
        }
    }

    QualityPanel {
        id: qualityPanel
        watching: root.watchMode
        x: (root.width - width) / 2
        y: -height - 12
    }
    Popup {
        id: devices
        width: 356
        height: options.implicitHeight + 36
        x: (root.width - width) / 2
        y: -height - 12
        padding: 18
        background: Rectangle { color: root.theme.surface; radius: 16; border.color: root.theme.border }
        contentItem: ColumnLayout {
            id: options
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                Label { text: qsTr("Media settings"); font.pixelSize: 17; font.weight: Font.DemiBold; Layout.fillWidth: true }
                ActionButton { glyph: "refresh"; kind: "quiet"; hint: qsTr("Refresh devices"); onClicked: Call.refreshDevices() }
            }
            Label { text: qsTr("Camera"); visible: !root.watchMode }
            ChoiceBox {
                visible: !root.watchMode
                Layout.fillWidth: true
                Accessible.name: qsTr("Camera")
                model: Call.videoDevices
                enabled: count && !Call.screenSharing
                currentIndex: Call.videoIndex
                displayText: count ? currentText : qsTr("No camera detected")
                onActivated: index => Call.videoIndex = index
            }
            Label { text: qsTr("Microphone"); visible: !root.watchMode }
            ChoiceBox {
                visible: !root.watchMode
                Layout.fillWidth: true
                Accessible.name: qsTr("Microphone")
                model: Call.microphoneDevices
                currentIndex: Call.microphoneIndex
                onActivated: index => Call.microphoneIndex = index
            }
            ValueSlider {
                visible: !root.watchMode
                Layout.fillWidth: true
                value: Call.micVolume
                onMoved: Call.micVolume = value
                Accessible.name: qsTr("Microphone volume")
            }
            Label { text: qsTr("Speaker") }
            ChoiceBox {
                Layout.fillWidth: true
                Accessible.name: qsTr("Speaker")
                model: Call.speakerDevices
                currentIndex: Call.speakerIndex
                onActivated: index => Call.speakerIndex = index
            }
            ValueSlider {
                Layout.fillWidth: true
                value: Call.speakerVolume
                onMoved: Call.speakerVolume = value
                Accessible.name: qsTr("Speaker volume")
            }
        }
    }
}
