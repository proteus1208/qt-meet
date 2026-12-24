import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "../theme"

Rectangle {
    id: panel
    signal closeRequested()
    readonly property Theme theme: Theme {}
    property string category: "image"
    property int limit: 60
    color: theme.surface
    function refresh() {
        if (visible)
            list.model = Chat.shared(category, limit)
    }
    onVisibleChanged: Qt.callLater(refresh)
    onCategoryChanged: { limit = 60; refresh() }
    Component.onCompleted: refresh()
    Connections {
        target: Chat
        function onSharedChanged() { panel.refresh() }
        function onActiveConversationChanged() { panel.limit = 60; panel.refresh() }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: panel.theme.gap
        RowLayout {
            Layout.fillWidth: true
            Label { Layout.fillWidth: true; text: qsTr("Shared"); font.pixelSize: 18; font.weight: Font.DemiBold }
            ActionButton { kind: "quiet"; glyph: "close"; hint: qsTr("Close"); onClicked: panel.closeRequested() }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 3
            Repeater {
                model: ["image", "video", "link"]
                delegate: ActionButton {
                    required property int index
                    required property string modelData
                    text: [qsTr("Images"), qsTr("Videos"), qsTr("Links")][index]
                    font.pixelSize: 12
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    implicitHeight: 34
                    kind: modelData === panel.category ? "selected" : "quiet"
                    onClicked: panel.category = modelData
                }
            }
        }
        ListView {
            id: list
            Layout.fillHeight: true
            Layout.fillWidth: true
            clip: true
            reuseItems: true
            spacing: panel.theme.gapSm
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                id: row
                required property var modelData
                width: list.width
                height: panel.category === "image" ? 178 : 66
                color: panel.theme.surfaceAlt
                radius: 12
                ChatPhoto {
                    id: thumb
                    visible: panel.category === "image"
                    fileId: visible ? row.modelData.value : ""
                    x: 6; y: 6
                    width: parent.width - 12; height: 126
                }
                ListView.onPooled: thumb.pooled = true
                ListView.onReused: thumb.pooled = false
                RowLayout {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 7
                    height: thumb.visible ? 32 : 52
                    Label {
                        Layout.fillWidth: true
                        Layout.leftMargin: 4
                        textFormat: Text.PlainText
                        text: panel.category === "link" ? row.modelData.value : row.modelData.name
                        elide: Text.ElideMiddle
                        color: panel.category === "link" ? panel.theme.accent : panel.theme.text
                        font.pixelSize: 13
                    }
                    ActionButton {
                        implicitHeight: 32
                        glyph: panel.category === "link" ? "arrow" : panel.category === "video" ? "play" : "download"
                        hint: panel.category === "image" ? qsTr("Download image") : qsTr("Open")
                        onClicked: {
                            const id = row.modelData.value
                            if (panel.category === "link") {
                                if (/^https?:\/\//i.test(id)) Qt.openUrlExternally(id)
                            } else if (panel.category === "video") {
                                Explorer.openMedia(Chat.attachmentUrl(id), row.modelData.name)
                            } else Chat.downloadAttachment(id, row.modelData.name)
                        }
                    }
                }
            }
            Label {
                visible: list.count === 0
                anchors.centerIn: parent
                text: qsTr("Nothing shared yet")
                color: panel.theme.textDim
            }
            footer: ActionButton {
                visible: list.count >= panel.limit || Chat.hasMoreMessages
                text: qsTr("Load earlier items")
                onClicked: {
                    if (list.count >= panel.limit) { panel.limit += 60; panel.refresh() }
                    else Chat.loadMore()
                }
            }
        }
    }
}
