import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "../theme"

Rectangle {
    id: bar
    objectName: "desktopHeader"
    required property var host
    property bool admin: false
    property bool session: false
    property bool multimedia: false
    property string symbol: "video"
    property alias tools: toolsRow.data
    property bool maxHovered: false
    property bool maxPressed: false
    function showLayouts() { picker.offer() }
    WindowLayouts { id: picker; host: bar.host; hovering: bar.maxHovered }
    readonly property Theme theme: Theme {}
    readonly property bool windows: Qt.platform.os === "windows"
    readonly property bool maximized: host.visibility === Window.Maximized
    readonly property real buttonWidth: 46
    readonly property real controlsWidth: buttons.width + toolsRow.width + 10
    readonly property color ink: (admin || multimedia) && theme.dark ? "#eef4ff" : theme.text
    implicitHeight: 40
    height: visible ? implicitHeight : 0
    color: admin && theme.dark ? "#122741" : multimedia && theme.dark ? "#181b23" : theme.surface
    Component.onCompleted: if (windows) Shell.installFrame(host, bar)
    function toggleSize() { Shell.setMaximized(host, !maximized) }
    Item {
        anchors.fill: parent
        anchors.rightMargin: bar.controlsWidth
        visible: !bar.windows
        TapHandler { onDoubleTapped: bar.toggleSize() }
        DragHandler { target: null; onActiveChanged: if (active) bar.host.startSystemMove() }
    }
    RowLayout {
        anchors.left: parent.left
        anchors.leftMargin: 15
        anchors.right: toolsRow.left
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10
        Image { visible: !bar.session; source: "../theme/AppIcon.svg"; sourceSize: Qt.size(23,23) }
        Glyph { visible: bar.session; name: bar.symbol; color: bar.ink; size: 17 }
        Label {
            text: bar.session ? bar.host.title : "QtMeet"
            Layout.fillWidth: !bar.admin
            color: bar.ink
            textFormat: Text.PlainText
            font.pixelSize: bar.session ? 14 : 16
            font.weight: Font.DemiBold
            elide: Text.ElideMiddle
        }
        Rectangle { visible: bar.admin; width: 1; height: 16; color: bar.theme.border }
        Label { visible: bar.admin; Layout.fillWidth: true; text: qsTr("Server administration"); color: bar.theme.dark ? "#d2e5ff" : bar.theme.textMuted }
    }
    Row {
        id: toolsRow
        anchors.right: buttons.left
        anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4
    }
    Row {
        id: buttons
        anchors.right: parent.right
        Repeater {
            model: bar.windows ? 3 : 0
            Button {
                id: button
                required property int index
                objectName: ["windowMinimize","windowMaximize","windowClose"][index]
                width: bar.buttonWidth
                height: bar.height
                padding: 0
                readonly property bool hot: hovered || visualFocus || (index === 1 && bar.maxHovered)
                property bool quitting: false
                readonly property bool canQuit: index===2 && !bar.session
                onHoveredChanged: quitting=canQuit && hovered && Shell.quitModifier()
                Timer {
                    interval: 55
                    repeat: true
                    running: button.canQuit && button.hovered
                    onTriggered: button.quitting=Shell.quitModifier()
                }
                ToolTip.visible: canQuit && hovered
                ToolTip.delay: 500
                ToolTip.text: quitting ? qsTr("Quit QtMeet") : qsTr("Close · Ctrl or Shift to quit")
                Accessible.name: [qsTr("Minimize"),bar.maximized ? qsTr("Restore") : qsTr("Maximize"),quitting ? qsTr("Quit QtMeet") : qsTr("Close")][index]
                background: Rectangle {
                    color: !button.hot ? "transparent" : button.index === 2 ? "#c42b1c" : Qt.alpha(bar.ink,0.12)
                    opacity: button.down || (button.index === 1 && bar.maxPressed) ? 0.72 : 1
                }
                contentItem: Item {
                    Glyph {
                        anchors.centerIn: parent
                        name: ["minimize",bar.maximized ? "restore" : "maximize",button.quitting ? "power" : "close"][button.index]
                        size: 16
                        color: button.hot && button.index === 2 ? "white" : bar.ink
                    }
                }
                onClicked: {
                    if (index === 0) bar.host.showMinimized()
                    else if (index === 1) bar.toggleSize()
                    else if (canQuit && Shell.quitModifier()) Shell.quitApp()
                    else bar.host.close()
                }
            }
        }
    }
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: bar.admin && bar.theme.dark ? "#233c56" : bar.theme.border }
}
