import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Sits outside the captured stage, including in the compact window.
RowLayout {
    id: root
    required property var sessionCall
    property bool live: false
    property bool compact: false
    property bool chrome: true
    property int participants: 0
    property double since: Date.now()
    property double started: 0
    property double now: Date.now()
    spacing: 8
    height: 34
    function elapsed(from) {
        const s=Math.max(0,Math.floor((now-from)/1000))
        return (s>=3600 ? Math.floor(s/3600)+":" : "") +
               String(Math.floor(s/60)%60).padStart(2,"0")+":"+String(s%60).padStart(2,"0")
    }
    Connections {
        target: root.sessionCall
        function onRecordingChanged() {
            if (!root.sessionCall.recording) root.started=0
            else if (!root.started) { root.started=Date.now(); root.now=root.started; tick.restart() }
        }
    }
    onVisibleChanged: if (visible) { since=Date.now(); now=since }
    Timer { id: tick; interval: 1000; repeat: true; running: root.visible; onTriggered: root.now=Date.now() }
    component Badge: Rectangle {
        color: "#ce121722"; radius: 17
        implicitHeight: 34
        border.color: "#25ffffff"
    }
    Badge {
        visible: root.chrome && !root.compact
        implicitWidth: clockRow.implicitWidth+24
        Row {
            id: clockRow
            anchors.centerIn: parent
            spacing: 8
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: 4; color: root.live ? "#ff5267" : "#49dfae" }
            Label {
                text: root.live ? qsTr("LIVE") : root.elapsed(root.since)
                color: "white"; font.pixelSize: 13; font.weight: Font.DemiBold
            }
            Glyph { visible: root.participants>0; name:"people"; size:16; color:"#bdc8de"; anchors.verticalCenter: parent.verticalCenter }
            Label { visible: root.participants>0; text: root.participants; color:"white"; font.pixelSize:13 }
        }
    }
    Badge {
        visible: root.sessionCall.recording || root.sessionCall.savingRecording
        implicitWidth: recordRow.implicitWidth+24
        color: "#ec84253e"
        Row {
            id: recordRow; anchors.centerIn: parent; spacing: 7
            Rectangle { width: 8; height: 8; radius: 4; color: "white"; anchors.verticalCenter: parent.verticalCenter }
            Label {
                text: root.sessionCall.savingRecording ? qsTr("Saving…") : "REC  "+root.elapsed(root.started || root.now)
                color: "white"; font.pixelSize: 13; font.weight: Font.DemiBold
            }
            Glyph { visible: root.sessionCall.recording; name:"stop"; color:"white"; size:15; anchors.verticalCenter: parent.verticalCenter }
        }
        TapHandler { onTapped: root.sessionCall.stopRecording() }
        ToolTip.visible: stopHover.hovered
        ToolTip.text: qsTr("Stop recording")
        HoverHandler { id: stopHover; cursorShape: Qt.PointingHandCursor }
    }
    Badge {
        visible: !root.live && !root.compact && root.sessionCall.screenSharing &&
                 Qt.platform.os==="windows" && root.width>=(root.sessionCall.recording || root.sessionCall.savingRecording ? 405 : 265)
        implicitWidth: shareSound.implicitWidth+22
        Toggle {
            id: shareSound
            objectName: "liveShareSound"
            anchors.centerIn: parent
            implicitHeight: 30
            text: qsTr("Computer sound")
            font.pixelSize: 13
            enabled: !root.sessionCall.outputAsInput
            checked: root.sessionCall.shareAudio
            onToggled: root.sessionCall.shareAudio=checked
            contentItem: Label {
                text: shareSound.text
                leftPadding: 50
                color: "white"
                verticalAlignment: Text.AlignVCenter
            }
            ToolTip.visible: hovered
            ToolTip.text: root.sessionCall.outputAsInput ? qsTr("Computer sound is already selected as your microphone.")
                : root.sessionCall.excludesCallAudio ? qsTr("Share sound from all other apps, including notifications.")
                : qsTr("Share the default speaker, including QtMeet. Mute the call speaker if you hear echo.")
        }
    }
    Badge {
        visible: !!root.sessionCall.recordingPeers
        Layout.fillWidth: true
        Layout.maximumWidth: remote.implicitWidth+24
        color: "#ec84253e"
        Label {
            id: remote
            anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 12
            verticalAlignment: Text.AlignVCenter
            text: qsTr("Recording · %1").arg(root.sessionCall.recordingPeers)
            textFormat: Text.PlainText
            font.pixelSize: 13; color: "white"; elide: Text.ElideRight
        }
    }
    Item { Layout.fillWidth: true }
}
