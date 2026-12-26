import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme"

Item {
    id: page
    readonly property Theme theme: Theme {}
    property string title
    property string subtitle
    property string emptyTitle
    property string emptyBody
    property string symbol
    property var model
    property Component delegate
    property alias actions: tools.data
    property alias emptyActions: shortcuts.data
    property alias count: list.count
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 34
        spacing: 22
        RowLayout {
            Layout.fillWidth: true
            spacing: 20
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6
                Label { text: page.title; font.pixelSize: 28; font.weight: Font.DemiBold }
                Label {
                    Layout.fillWidth: true
                    color: page.theme.textMuted
                    text: page.subtitle
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                }
            }
            RowLayout { id: tools; spacing: 10 }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: page.theme.border }
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: page.theme.gapSm
            model: page.model
            delegate: page.delegate
            ScrollBar.vertical: ChatScrollBar {}
            Column {
                anchors.centerIn: parent
                spacing: page.theme.gap
                visible: list.count === 0
                Glyph {
                    anchors.horizontalCenter: parent.horizontalCenter
                    name: page.symbol
                    size: 44
                    color: page.theme.accent
                }
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: page.emptyTitle
                    font.pixelSize: 21
                    font.weight: Font.DemiBold
                }
                Label {
                    width: Math.min(440, list.width - 30)
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: page.emptyBody
                    color: page.theme.textMuted
                }
                Row { id:shortcuts; visible:children.length>0; anchors.horizontalCenter:parent.horizontalCenter; spacing:10 }
            }
        }
    }
}
