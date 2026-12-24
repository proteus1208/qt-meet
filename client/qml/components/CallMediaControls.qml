import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "../theme"

Rectangle {
    id: root
    required property var sessionCall
    required property var conversation
    property bool watchMode: false
    property bool chatOpen: false
    property string leaveText: qsTr("Hang up")
    signal leaveRequested()
    signal chatRequested()
    readonly property Theme theme: Theme {}
    readonly property bool compact: parent.width < (sessionCall.screenSharing ? 890 : 830)
    width: bar.implicitWidth + 24
    height: 70
    radius: 20
    color: theme.surface
    border.color: theme.border
    RowLayout {
        id: bar
        anchors.centerIn: parent
        spacing: root.theme.gapSm
        ActionButton {
            visible: !root.watchMode
            enabled: root.sessionCall.hasMicrophone
            glyph: "mic"
            text: root.compact ? "" : root.sessionCall.micEnabled ? qsTr("Mic on") : qsTr("Muted")
            ink: root.sessionCall.micEnabled ? theme.text : theme.danger
            hint: !enabled ? qsTr("No microphone detected") : root.sessionCall.micEnabled ? qsTr("Mute microphone") : qsTr("Unmute microphone")
            onClicked: root.sessionCall.micEnabled = !root.sessionCall.micEnabled
        }
        ActionButton {
            visible: !root.watchMode
            enabled: !root.sessionCall.screenSharing && root.sessionCall.videoDevices.length > 0
            glyph: "video"
            text: root.compact ? "" : root.sessionCall.cameraEnabled ? qsTr("Camera on") : qsTr("Camera off")
            hint: !root.sessionCall.videoDevices.length ? qsTr("No camera detected") : qsTr("Toggle camera")
            ink: root.sessionCall.cameraEnabled ? theme.text : theme.danger
            onClicked: root.sessionCall.cameraEnabled = !root.sessionCall.cameraEnabled
        }
        ActionButton {
            visible: !root.watchMode
            objectName: "shareScreen"
            glyph: "screen"
            kind: root.sessionCall.screenSharing ? "danger" : "secondary"
            text: root.compact ? "" : (root.sessionCall.screenSharing ? qsTr("Stop sharing") : qsTr("Share screen"))
            hint: root.sessionCall.screenSharing ? qsTr("Stop sharing %1").arg(root.sessionCall.shareTarget) : qsTr("Share an area, a window, one display or all displays")
            onClicked: {
                if (root.sessionCall.screenSharing) root.sessionCall.screenSharing = false
                else sharePicker.open()
            }
        }
        ActionButton {
            objectName: "sharingSettings"
            visible: !root.watchMode && root.sessionCall.screenSharing
            glyph: "chevron"
            kind: "selected"
            hint: qsTr("Sharing priority · %1").arg(sharePicker.modes[root.sessionCall.shareMode])
            onClicked: sharePicker.open()
        }
        ActionButton {
            glyph: "speaker"
            ink: root.sessionCall.speakerEnabled ? theme.text : theme.danger
            hint: root.sessionCall.speakerEnabled ? qsTr("Mute speaker") : qsTr("Unmute speaker")
            onClicked: root.sessionCall.speakerEnabled = !root.sessionCall.speakerEnabled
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
            text: root.compact ? "" : hint
            hint: qsTr("Chat")
            onClicked: root.chatRequested()
            Rectangle {
                objectName: "chatBadge"
                visible: root.conversation.activeUnread > 0 && !root.chatOpen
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
                    text: root.conversation.activeUnread > 99 ? "99+" : root.conversation.activeUnread
                }
            }
        }
        ActionButton {
            glyph: "exit"
            text: root.compact ? "" : root.leaveText
            hint: root.leaveText
            kind: "danger"
            onClicked: root.leaveRequested()
        }
    }

    ScreenSharePicker { id: sharePicker; sessionCall: root.sessionCall }
    Connections {
        target: root.sessionCall
        function onErrorOccurred(message) {
            failureLabel.text = message
            failure.open()
            clearError.restart()
        }
    }
    Popup {
        id: failure
        width: Math.min(400, root.parent.width - 36)
        x: (root.width - width) / 2
        y: -height - 12
        padding: 14
        background: PanelSurface { radius: root.theme.radiusSm; color: root.theme.dangerSoft; border.color: root.theme.danger }
        contentItem: Label { id: failureLabel; wrapMode: Text.Wrap; color: root.theme.danger; textFormat: Text.PlainText }
        Timer { id: clearError; interval: 5500; onTriggered: failure.close() }
    }
    QualityPanel { sessionCall: root.sessionCall;
        id: qualityPanel
        watching: root.watchMode
        x: (root.width - width) / 2
        y: -height - 12
    }
    Popup {
        id: devices
        width: 356
        height: Math.min(options.implicitHeight + 36, root.parent.height - root.height - 43)
        x: (root.width - width) / 2
        y: -height - 12
        padding: 18
        background: PanelSurface { color: root.theme.surface; radius: root.theme.radius; border.color: root.theme.border }
        contentItem: Flickable {
            contentHeight: options.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            ColumnLayout {
                id: options
                width: parent.width
                spacing: root.theme.gapSm
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: qsTr("Media settings"); font.pixelSize: 17; font.weight: Font.DemiBold; Layout.fillWidth: true }
                    ActionButton { glyph: "refresh"; kind: "quiet"; hint: qsTr("Refresh devices"); onClicked: root.sessionCall.refreshDevices() }
                }
                Label { text: qsTr("Camera"); visible: !root.watchMode }
                ChoiceBox {
                    visible: !root.watchMode
                    Layout.fillWidth: true
                    Accessible.name: qsTr("Camera")
                    model: root.sessionCall.videoDevices
                    enabled: count && !root.sessionCall.screenSharing
                    currentIndex: root.sessionCall.videoIndex
                    displayText: count ? currentText : qsTr("No camera detected")
                    onActivated: index => root.sessionCall.videoIndex = index
                }
                Label { text: qsTr("Audio input"); visible: !root.watchMode }
                Label {
                    visible: !root.watchMode && (root.sessionCall.microphoneDevices[root.sessionCall.microphoneIndex] || "").startsWith("Computer audio")
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: root.theme.textMuted
                    font.pixelSize: 12
                    text: qsTr("Shares all audio on this output instead of your microphone. Play the meeting through another device to avoid echo.")
                }
                ChoiceBox {
                    visible: !root.watchMode
                    Layout.fillWidth: true
                    Accessible.name: qsTr("Microphone")
                    model: root.sessionCall.microphoneDevices
                    currentIndex: root.sessionCall.microphoneIndex
                    onActivated: index => root.sessionCall.microphoneIndex = index
                }
                ValueSlider {
                    visible: !root.watchMode
                    Layout.fillWidth: true
                    value: root.sessionCall.micVolume
                    onMoved: root.sessionCall.micVolume = value
                    Accessible.name: qsTr("Microphone volume")
                }
                Label { text: qsTr("Speaker") }
                ChoiceBox {
                    Layout.fillWidth: true
                    Accessible.name: qsTr("Speaker")
                    model: root.sessionCall.speakerDevices
                    currentIndex: root.sessionCall.speakerIndex
                    onActivated: index => root.sessionCall.speakerIndex = index
                }
                ValueSlider {
                    Layout.fillWidth: true
                    value: root.sessionCall.speakerVolume
                    onMoved: root.sessionCall.speakerVolume = value
                    Accessible.name: qsTr("Speaker volume")
                }
            }
        }
    }
}
