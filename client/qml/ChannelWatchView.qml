import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "components"
import "theme"

Page {
    id: page
    required property var sessionCall
    required property var conversation
    objectName: "ChannelWatchView"
    title: page.sessionCall.channelName.length ? page.sessionCall.channelName : qsTr("Live channel")

    readonly property Theme theme: Theme {}

    Connections {
        target: page.sessionCall
        function onErrorOccurred(message) {
            errorLabel.text = message
        }
    }

    header: ToolBar {
        implicitHeight: 68
        background: Rectangle { color: theme.surface }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: page.theme.gap

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    text: page.sessionCall.channelName.length ? page.sessionCall.channelName : qsTr("Live channel")
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: theme.text
                    font.bold: true
                    font.pixelSize: 15
                }
                Label {
                    text: qsTr("Live · IPTV")
                    color: theme.textMuted
                    font.pixelSize: 12
                }
            }

            Label {
                id: errorLabel
                color: "#FBBF24"
                visible: text.length > 0
                elide: Text.ElideRight
                Layout.maximumWidth: 220
            }

            ChoiceBox {
                objectName: "channelAudio"
                Layout.preferredWidth: Math.min(280, page.width * 0.36)
                visible: count > 1
                model: page.sessionCall.channelAudioChoices
                currentIndex: page.sessionCall.channelAudioIndex
                Accessible.name: qsTr("Audio track")
                ToolTip.visible: hovered
                ToolTip.text: currentText
                displayText: qsTr("Audio · %1").arg(currentText)
                onActivated: index => page.sessionCall.selectChannelAudio(index)
            }

            ActionButton {
                kind: "danger"
                text: qsTr("Leave")
                onClicked: page.sessionCall.leaveChannel()
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: theme.bg
    }

    Item {
        anchors.fill: parent
        anchors.margins: page.theme.gap
        anchors.bottomMargin: controls.height + 24

        Repeater {
            model: page.sessionCall.participants
            delegate: Item {
                id: cell
                anchors.fill: parent
                required property string displayName
                required property bool audioOn
                required property int voiceLevel
                required property bool isLocal
                required property var userId
                visible: !cell.isLocal

                VideoTile {
                    id: tile
                    anchors.fill: parent
                    displayName: cell.displayName
                    audioOn: cell.audioOn
                    voiceLevel: cell.voiceLevel
                    isLocal: false

                    Component.onCompleted: {
                        if (cell.userId)
                            page.sessionCall.attachVideoSink(cell.userId, tile.videoSink)
                    }
                    Component.onDestruction: {
                        if (cell.userId)
                            page.sessionCall.detachVideoSink(cell.userId)
                    }
                }
            }
        }
    }

    CallMediaControls { sessionCall: page.sessionCall; conversation: page.conversation;
        id: controls
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 18
        watchMode: true
        leaveText: qsTr("Leave")
        onLeaveRequested: page.sessionCall.leaveChannel()
    }
}
