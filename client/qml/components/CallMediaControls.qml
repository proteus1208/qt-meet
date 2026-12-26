import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "../theme"

Rectangle {
    id: root
    required property var sessionCall
    required property var conversation
    property Item stage: null
    property bool watchMode: false
    property bool chatOpen: false
    property string leaveText: qsTr("Hang up")
    signal leaveRequested()
    signal chatRequested()
    readonly property Theme theme: Theme {}
    readonly property bool interacting: hover.hovered || qualityPanel.visible || devices.visible ||
                                        sourceMenu.visible || sharePicker.visible || tracks.popup.visible || failure.visible || saved.visible || volume.pressed
    readonly property bool dense: !watchMode && width<685
    readonly property int buttonSize: dense ? 34 : 42
    readonly property bool roomy: parent.width >= (watchMode ? 780 : sessionCall.screenSharing ? 872 : 796)
    width: watchMode ? parent.width-32 : parent.width
    height: watchMode ? 50 : 74
    color: watchMode ? "transparent" : "#1b1e24"
    Rectangle {
        visible: !root.watchMode
        anchors.top: parent.top
        width: parent.width; height: 1; color: "#2c3039"
    }
    HoverHandler { id: hover }
    component ControlButton: ActionButton {
        id: button
        property bool active: false
        property bool alert: false
        property bool end: false
        implicitHeight: root.buttonSize
        cornerRadius: implicitHeight / 2
        iconSize: root.dense ? 18 : 20
        kind: "quiet"
        ink: active ? "#161c28" : alert ? "#ff9eaa" : "white"
        background: Rectangle {
            radius: button.cornerRadius
            color: button.end ? (button.hovered ? "#ff5368" : "#df3552") :
                   button.active ? "#edf1ff" : button.alert ? "#633343" :
                   button.hovered ? "#424954" : root.watchMode ? "#30000000" : "#30353e"
            border.color: button.visualFocus ? "white" : "transparent"
            Behavior on color { ColorAnimation { duration: 120 } }
        }
    }
    component Device: Rectangle {
        id: device
        required property bool mic
        readonly property bool on: mic ? root.sessionCall.micEnabled && root.sessionCall.hasMicrophone : root.sessionCall.cameraEnabled
        readonly property int split: root.dense ? 24 : 30
        implicitWidth: toggle.implicitWidth + split
        implicitHeight: root.buttonSize
        radius: height / 2
        color: !on && toggle.enabled ? "#593039" : "#30353e"
        ActionButton {
            id: toggle
            objectName: device.mic ? "micToggle" : "cameraToggle"
            implicitHeight: root.buttonSize
            implicitWidth: implicitHeight + (device.mic ? root.dense ? 19 : 25 : 0)
            cornerRadius: height/2
            enabled: device.mic ? root.sessionCall.hasMicrophone :
                     root.sessionCall.videoDevices.length>0
            hint: device.mic ? (!enabled ? qsTr("No microphone detected") : device.on ? qsTr("Mute microphone") : qsTr("Unmute microphone"))
                             :
                               !enabled ? qsTr("No camera detected") : device.on ? qsTr("Turn camera off") : qsTr("Turn camera on")
            onClicked: {
                if (device.mic) root.sessionCall.micEnabled = !root.sessionCall.micEnabled
                else root.sessionCall.cameraEnabled = !root.sessionCall.cameraEnabled
            }
            background: Rectangle {
                radius: height/2
                color: device.on ? (toggle.hovered ? "#555f70" : "#404755") : toggle.enabled ? "#ffc3c9" : "#0cffffff"
                border.color: toggle.visualFocus ? "white" : "transparent"
            }
            contentItem: Item {
                Row {
                    anchors.centerIn: parent
                    spacing: root.dense ? 4 : 7
                    Glyph {
                        anchors.verticalCenter: parent.verticalCenter
                        name: device.mic ? (device.on ? "mic" : "micOff") : device.on ? "video" : "videoOff"
                        color: device.on || !toggle.enabled ? "white" : "#751b2e"
                        size: root.dense ? 17 : 20
                    }
                    MicDots {
                        objectName: device.mic ? "micDots" : ""
                        anchors.verticalCenter: parent.verticalCenter
                        visible: device.mic
                        level: device.on ? root.sessionCall.localLevel : 0
                        dot: root.dense ? 3 : 4
                        quiet: device.on || !toggle.enabled ? "#c4cad7" : "#963649"
                    }
                }
            }
        }
        ActionButton {
            id: thumb
            anchors.right: parent.right
            objectName: device.mic ? "micSources" : "cameraSources"
            width: device.split
            height: parent.height
            glyph: "dropup"
            iconSize: 16
            cornerRadius: width/2
            kind: "quiet"
            ink: "white"
            hint: device.mic ? qsTr("Choose microphone") : qsTr("Choose camera")
            background: Rectangle {
                color: thumb.hovered ? "#22ffffff" : "transparent"
                border.color: thumb.visualFocus ? "white" : "transparent"
                radius: width/2
            }
            onClicked: {
                sourceMenu.mic=device.mic
                sourceMenu.x=Math.min(root.width-sourceMenu.width-10,Math.max(10,device.mapToItem(root,0,0).x))
                sourceMenu.open()
            }
        }
    }
    RowLayout {
        id: bar
        anchors.centerIn: parent
        width: root.width - (root.watchMode ? 0 : root.dense ? 16 : 32)
        spacing: root.dense ? 2 : root.watchMode && root.width<520 ? 4 : 7
        Device { visible: !root.watchMode; mic: true }
        Device { visible: !root.watchMode; mic: false }
        Item { visible: !root.watchMode; Layout.fillWidth: true }
        RowLayout {
            visible:root.watchMode
            Layout.preferredWidth:0; Layout.fillWidth:true
            spacing:root.width<540 ? 2 : 7
            ControlButton {
                glyph: root.Window.window?.full ? "collapse" : "expand"
                hint: qsTr("Fullscreen (F11)")
                onClicked: root.Window.window.toggleFull()
            }
            ControlButton {
                objectName: root.watchMode?"showQuality":"watchQuality"
                glyph: "signal"; ink: qualityPanel.tone
                hint: qsTr("Connection quality · %1").arg(qualityPanel.stateLabel)
                onClicked: qualityPanel.open()
            }
            ChoiceBox {
                id: tracks
                objectName: "channelAudio"
                visible: root.watchMode && tracks.count>1
                Layout.preferredWidth: Math.min(220,Math.max(68,root.width*.5-155))
                Layout.minimumWidth: 64
                model: root.watchMode ? root.sessionCall.channelAudioChoices : []
                currentIndex: root.sessionCall.channelAudioIndex
                Accessible.name: qsTr("Audio track")
                displayText: root.roomy ? qsTr("Audio · %1").arg(currentText) : currentText
                onActivated: index => root.sessionCall.selectChannelAudio(index)
            }
            Item { Layout.fillWidth:true }
        }
        ControlButton {
            id: record
            objectName: "recordSession"
            enabled: root.sessionCall.recordingAllowed && !root.sessionCall.savingRecording
            glyph: root.sessionCall.recording ? "stop" : "record"
            ink: root.sessionCall.recording ? "white" : enabled ? "#ff637a" : "white"
            end: root.sessionCall.recording
            text: root.roomy && root.watchMode && enabled ? (end ? qsTr("Stop") : qsTr("Record")) : ""
            hint: !root.sessionCall.recordingAllowed ? qsTr("Recording is disabled by the channel administrator") :
                  end ? qsTr("Stop recording") : root.watchMode ? qsTr("Save the live stream to Videos / QtMeet") :
                  qsTr("Record the stage and session audio, including muted playback. Participants will see a recording indicator.")
            onClicked: {
                if (end) root.sessionCall.stopRecording()
                else root.sessionCall.startRecording(root.stage)
            }
        }
        RowLayout {
            visible:true
            Layout.fillWidth:root.watchMode; Layout.preferredWidth:root.watchMode ? 0 : implicitWidth
            spacing:2
            Item { Layout.fillWidth:true; visible:root.watchMode }
        ControlButton {
            id: soundIcon
            glyph: root.sessionCall.speakerEnabled && root.sessionCall.speakerVolume>0 ? "speaker" : "muted"
            hint: root.sessionCall.speakerEnabled && root.sessionCall.speakerVolume>0 ? qsTr("Mute speaker") : qsTr("Unmute speaker")
            implicitHeight: root.dense ? 25 : 32
            background: Rectangle { color: soundIcon.hovered || soundIcon.visualFocus ? "#24ffffff" : "transparent"; radius: height/2 }
            onClicked: {
                if (root.sessionCall.speakerVolume===0) {
                    root.sessionCall.speakerVolume=0.65
                    root.sessionCall.speakerEnabled=true
                } else root.sessionCall.speakerEnabled = !root.sessionCall.speakerEnabled
            }
        }
        ValueSlider {
            id: volume
            objectName: "volumeSlider"
            Layout.preferredWidth: root.roomy ? 115 : root.dense ? 60 : 82
            Layout.minimumWidth: 48
            value: root.sessionCall.speakerEnabled ? root.sessionCall.speakerVolume : 0
            onMoved: {
                root.sessionCall.speakerVolume=value
                root.sessionCall.speakerEnabled=value>0
            }
            Accessible.name: qsTr("Speaker volume")
            ToolTip.visible: pressed
            ToolTip.text: Math.round(value*100)+"%"
            background: Rectangle {
                x: 10; y: (volume.height-height)/2
                width: volume.width-20; height: 5; radius: height/2
                color: "#596272"
                Rectangle { width: volume.position*parent.width; height: parent.height; radius: parent.radius; color: "#78b8ff" }
            }
            handle: Rectangle {
                implicitWidth: 12; implicitHeight: 12; radius: 6
                x: 4+volume.visualPosition*(volume.width-20)
                y: (volume.height-height)/2
                color: "white"
                border.color: volume.visualFocus ? "#2793ff" : "transparent"
                scale: volume.pressed || volume.hovered ? 1.22 : 1
                Behavior on scale { NumberAnimation { duration: 90 } }
            }
        }
        }
        Item { visible: !root.watchMode; Layout.fillWidth: true }
        ControlButton {
            objectName: "shareScreen"
            visible: !root.watchMode
            glyph: "screen"
            active: root.sessionCall.screenSharing
            text: root.roomy ? (active ? qsTr("Stop sharing") : qsTr("Share")) : ""
            Rectangle {
                visible: root.sessionCall.shareAudio
                anchors.top: parent.top; anchors.right: parent.right
                anchors.margins: -3
                width: 18; height: 18; radius: 9; color: "#40dbb5"
                Glyph { anchors.centerIn: parent; name: "speaker"; size: 13; color: "#132d26" }
            }
            hint: active ? qsTr("Stop sharing %1").arg(root.sessionCall.shareTarget) : qsTr("Share screen")
            onClicked: {
                if (active) root.sessionCall.screenSharing=false
                else sharePicker.open()
            }
        }
        ControlButton {
            objectName: "sharingSettings"
            visible: !root.watchMode && root.sessionCall.screenSharing
            glyph: "dropup"
            implicitHeight: root.dense ? 24 : 32
            hint: qsTr("Sharing settings · %1").arg(sharePicker.modes[root.sessionCall.shareMode])
            onClicked: sharePicker.open()
        }
        Item { visible: !root.watchMode; Layout.fillWidth: true }
        ControlButton {
            visible: !root.watchMode
            glyph: "settings"; hint: qsTr("Media settings")
            onClicked: devices.open()
        }
        ControlButton {
            visible:!root.watchMode; objectName: root.watchMode?"callQuality":"showQuality"
            glyph: "signal"; ink: qualityPanel.tone
            hint: qsTr("Connection quality · %1").arg(qualityPanel.stateLabel)
            onClicked: qualityPanel.open()
        }
        ControlButton {
            visible:!root.watchMode
            glyph: root.Window.window?.full ? "collapse" : "expand"
            hint: qsTr("Fullscreen (F11)")
            onClicked: root.Window.window.toggleFull()
        }
        ControlButton {
            objectName: "toggleChat"
            visible: !root.watchMode
            glyph: "chat"; active: root.chatOpen; hint: qsTr("Chat")
            onClicked: root.chatRequested()
            Rectangle {
                objectName: "chatBadge"
                visible: (root.conversation?.activeUnread || 0)>0 && !root.chatOpen
                anchors.right: parent.right; anchors.top: parent.top
                anchors.margins: -4
                height: 20; width: Math.max(height,badgeCount.implicitWidth+10); radius: 10
                color: "#da3657"
                Label {
                    id: badgeCount
                    anchors.centerIn: parent; color: "white"; font.bold: true; font.pixelSize: 12
                    text: root.conversation?.activeUnread>99 ? "99+" : (root.conversation?.activeUnread || 0)
                }
            }
        }
        Item { visible: !root.watchMode; Layout.fillWidth: true }
        ControlButton {
            visible: !root.watchMode
            objectName: "endSession"
            glyph: "hangup"
            text: root.roomy ? root.leaveText : ""
            hint: root.leaveText
            end: true
            onClicked: root.leaveRequested()
        }
    }
    Popup {
        id: saved
        width: Math.min(460,root.parent.width-28)
        x: (root.width-width)/2
        y: -height-12
        padding: 14
        background: PanelSurface { radius: 14 }
        contentItem: RowLayout {
            Glyph { name: "check"; color: root.theme.success }
            Label { id: savedPath; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText; color: root.theme.text }
            ActionButton { glyph: "copy"; kind: "quiet"; hint: qsTr("Copy path"); onClicked: Chat.copyText(saved.path) }
        }
        property string path
        Timer { id: closeSaved; interval: 6000; onTriggered: saved.close() }
    }
    ScreenSharePicker { id: sharePicker; sessionCall: root.sessionCall }
    Connections {
        target: root.sessionCall
        function onRecordingSaved(path) {
            saved.path=path
            savedPath.text=qsTr("Recording saved") + "\n" + path
            saved.open()
            closeSaved.restart()
        }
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
        id: sourceMenu
        objectName: "sourceMenu"
        property bool mic: true
        function stopTest() {
            if (testInput.checked) {
                testInput.checked=false
                root.sessionCall.previewDevices(null,false,false)
            }
        }
        onAboutToHide: stopTest()
        Connections {
            target: root.sessionCall
            function onMicEnabledChanged() { sourceMenu.stopTest() }
            function onDeviceSelectionChanged() { sourceMenu.stopTest() }
            function onErrorOccurred() { sourceMenu.stopTest() }
        }
        readonly property var entries: mic ? root.sessionCall.microphoneDevices : root.sessionCall.videoDevices
        readonly property int current: mic ? root.sessionCall.microphoneIndex : root.sessionCall.videoIndex
        width: Math.min(360,root.width-20)
        height: Math.min(root.parent.height-root.height-24, Math.max(1,Math.min(6,entries.length))*43+(mic?102:63))
        padding: 10
        y: -height-4
        focus: true
        background: PanelSurface { color: root.theme.surface; radius: 15; border.color: root.theme.border }
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 100 }
        }
        onOpened: if (current>=0) sources.positionViewAtIndex(current,ListView.Contain)
        contentItem: ColumnLayout {
            spacing: 5
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 8
                Glyph { name: sourceMenu.mic ? "mic" : "video"; size: 18; color: root.theme.textMuted }
                Label {
                    Layout.fillWidth: true
                    text: sourceMenu.mic ? qsTr("Microphone") : qsTr("Camera")
                    color: root.theme.text
                    font.weight: Font.DemiBold
                }
                MicDots {
                    visible: sourceMenu.mic
                    level: testInput.checked ? root.sessionCall.previewLevel : root.sessionCall.micEnabled ? root.sessionCall.localLevel : 0
                    quiet: root.theme.textDim; ink: root.theme.success
                }
                ActionButton {
                    id: testInput
                    objectName: "testMic"
                    visible: sourceMenu.mic && !root.sessionCall.micEnabled && root.sessionCall.hasMicrophone
                    implicitHeight: 30
                    checkable: true
                    text: checked ? qsTr("Stop test") : qsTr("Test mic")
                    hint: qsTr("Check the input level locally while muted")
                    kind: checked ? "selected" : "secondary"
                    onClicked: root.sessionCall.previewDevices(null,false,checked)
                }
                ActionButton { implicitHeight: 33; glyph: "refresh"; kind: "quiet"; hint: qsTr("Refresh devices"); onClicked: root.sessionCall.refreshDevices() }
            }
            ListView {
                id: sources
                Layout.fillWidth: true
                Layout.fillHeight: true
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                model: sourceMenu.visible ? sourceMenu.entries : null
                spacing: 2
                ScrollBar.vertical: ChatScrollBar {}
                delegate: ActionButton {
                    required property int index
                    required property string modelData
                    objectName: "deviceSource-"+index
                    width: sources.width-6
                    implicitHeight: 41
                    text: modelData
                    hint: modelData
                    alignLeft: true
                    enabled: sourceMenu.mic ? !(root.sessionCall.shareAudio && index>=root.sessionCall.firstComputerInput) : true
                    glyph: index===sourceMenu.current ? "check" : !sourceMenu.mic ? "video" : index>=root.sessionCall.firstComputerInput ? "speaker" : "mic"
                    kind: index===sourceMenu.current ? "selected" : "quiet"
                    Accessible.checked: index===sourceMenu.current
                    onClicked: {
                        if (sourceMenu.mic) root.sessionCall.microphoneIndex=index
                        else root.sessionCall.videoIndex=index
                        sourceMenu.close()
                    }
                }
                Label {
                    anchors.centerIn: parent
                    visible: !sources.count
                    color: root.theme.textMuted
                    text: sourceMenu.mic ? qsTr("No microphone detected") : qsTr("No camera detected")
                }
            }
            RowLayout {
                visible: sourceMenu.mic
                Layout.leftMargin: 8
                Layout.rightMargin: 8
                Label { text: qsTr("Input level"); color: root.theme.textMuted; font.pixelSize: 13 }
                ValueSlider {
                    Layout.fillWidth: true
                    value: root.sessionCall.micVolume
                    Accessible.name: qsTr("Microphone volume")
                    onMoved: root.sessionCall.micVolume=value
                }
            }
        }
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
            ScrollBar.vertical: ChatScrollBar {}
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
                    enabled: count>0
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
                Label { text: qsTr("Speaker · System default") }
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
