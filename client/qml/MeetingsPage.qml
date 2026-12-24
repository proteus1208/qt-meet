import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import QtMultimedia
import "components"
import "theme"

Item {
    id: root
    readonly property Theme theme: Theme {}
    readonly property bool compact: width<740
    readonly property bool available: visible && Session.loggedIn && Call.state===0 && !Call.joining
    property string deviceError
    function syncPreview() {
        if (!screen || !mic || !camera) return
        deviceError=""
        Call.previewDevices(screen.videoSink,available && camera.enabled && camera.checked,available && mic.enabled && mic.checked)
    }
    onVisibleChanged: if (!visible && mic && camera) { mic.checked=false; camera.checked=false }
    onAvailableChanged: {
        if (!available && mic && camera && !Call.joining) {
            mic.checked=false
            camera.checked=false
        }
        Qt.callLater(syncPreview)
    }
    Connections {
        target:Call
        function onDeviceSelectionChanged() { Qt.callLater(root.syncPreview) }
        function onPreviewError(message) { root.deviceError=message }
    }
    Flickable {
        anchors.fill:parent
        clip:true
        contentWidth:width
        contentHeight:Math.max(height,stage.implicitHeight+48)
        boundsBehavior:Flickable.StopAtBounds
        ScrollBar.vertical:ScrollBar {}
        ColumnLayout {
            id:stage
            width:Math.min(1000,parent.width-(root.compact ? 32:72))
            anchors.centerIn:parent
            spacing:20
            ColumnLayout {
                spacing:5
                Label { text:qsTr("Meetings"); font.pixelSize:30; font.weight:Font.DemiBold }
                Label {
                    Layout.fillWidth:true
                    wrapMode:Text.Wrap
                    text: Call.joining ? qsTr("Connecting to the meeting…") : Call.state!==0 ?
                        qsTr("You’re in another session. New meetings start with your camera and microphone off.") :
                        qsTr("Check your camera and microphone. Only you can see this preview.")
                    color:root.theme.textMuted
                }
            }
            GridLayout {
                Layout.fillWidth:true
                columns:root.compact ? 1:2
                columnSpacing:22; rowSpacing:14
                ColumnLayout {
                    Layout.fillWidth:true
                    Layout.preferredWidth:570
                    spacing:12
                    Rectangle {
                        Layout.fillWidth:true
                        Layout.preferredHeight:Math.max(210,Math.min(340,width*0.57))
                        radius:20; color:"#181c30"
                        Image {
                            anchors.fill:parent; anchors.margins:1
                            source:"theme/Dusk.svg"
                            fillMode:Image.PreserveAspectCrop
                            clip:true
                            opacity:0.42
                            visible:!screen.visible
                        }
                        VideoOutput {
                            id:screen
                            objectName:"meetingPreview"
                            anchors.fill:parent
                            visible:root.available && camera.checked && camera.enabled && sourceRect.width>0
                            mirrored:true
                            fillMode:VideoOutput.PreserveAspectFit
                        }
                        Column {
                            anchors.centerIn:parent
                            anchors.verticalCenterOffset:-20
                            spacing:12
                            visible:!screen.visible
                            Avatar { anchors.horizontalCenter:parent.horizontalCenter; name:Session.displayName; seed:Session.userId; size:Math.min(100,stage.width*0.14) }
                            Label { anchors.horizontalCenter:parent.horizontalCenter; text:camera.checked && root.available ? (root.deviceError ? qsTr("Camera unavailable") : qsTr("Starting camera…")) : qsTr("Camera off"); color:"#efedff"; font.pixelSize:14 }
                        }
                        Row {
                            anchors.horizontalCenter:parent.horizontalCenter
                            anchors.bottom:parent.bottom; anchors.bottomMargin:16; spacing:10
                            ActionButton {
                                id:mic
                                objectName:"meetingMic"
                                checkable:true
                                enabled:root.available && Call.hasMicrophone
                                glyph:"mic"
                                kind:checked ? "primary" : "secondary"
                                text:checked ? qsTr("Mic on"):qsTr("Muted")
                                onToggled:Qt.callLater(root.syncPreview)
                            }
                            ActionButton {
                                id:camera
                                objectName:"meetingCamera"
                                checkable:true
                                enabled:root.available && Call.cameraDevices.length>0
                                glyph:"video"
                                kind:checked ? "primary" : "secondary"
                                text:checked ? qsTr("Camera on"):qsTr("Camera off")
                                onToggled:Qt.callLater(root.syncPreview)
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth:true
                        Glyph { name:"video"; color:root.theme.textMuted; size:20 }
                        ChoiceBox {
                            Layout.fillWidth:true
                            Layout.minimumWidth:0
                            model:Call.cameraDevices.length ? Call.cameraDevices : [qsTr("No camera detected")]
                            currentIndex:Call.cameraIndex
                            enabled:root.available && Call.cameraDevices.length>0
                            onActivated:index=>Call.cameraIndex=index
                        }
                    }
                    RowLayout {
                        Layout.fillWidth:true
                        Glyph { name:"mic"; color:root.theme.textMuted; size:20 }
                        ChoiceBox {
                            Layout.fillWidth:true
                            Layout.minimumWidth:0
                            model:Call.microphoneDevices
                            currentIndex:Call.microphoneIndex
                            enabled:root.available && (Call.hasMicrophone || count>1)
                            onActivated:index=>Call.microphoneIndex=index
                        }
                        Row {
                            spacing:3
                            objectName:"meetingLevel"
                            Repeater {
                                model:12
                                Rectangle {
                                    required property int index
                                    width:4; height:19; radius:2
                                    color:index<Call.previewLevel ? (index>9 ? "#f59b4b" : root.theme.success) : root.theme.border
                                    Behavior on color { ColorAnimation { duration:80 } }
                                }
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth:true; visible:!!text; text:root.deviceError; textFormat:Text.PlainText
                        color:root.theme.danger; wrapMode:Text.Wrap
                    }
                }
                ColumnLayout {
                    Layout.fillWidth:true
                    Layout.preferredWidth:358
                    spacing:16
                    MeetingForm { Layout.fillWidth:true; joining:true }
                    MeetingForm { Layout.fillWidth:true }
                }
            }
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
            if (!visible || !requestedCode || !Session.loggedIn || Call.joining) {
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
        implicitWidth: 282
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
                    enabled: !Call.joining && (!form.joining || !!field.text.trim())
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
