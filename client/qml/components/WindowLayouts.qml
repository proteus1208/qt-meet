import QtQuick
import QtQuick.Controls
import QtMeet
import "../theme"

Popup {
    id: picker
    objectName: "windowLayouts"
    required property var host
    required property bool hovering
    readonly property Theme theme: Theme {}
    property rect area
    function offer() {
        if (!host || !host.active || host.visibility !== Window.Windowed) return
        area = Shell.snapArea(host)
        if (area.width >= host.minimumWidth*2) open()
    }
    readonly property bool thirds: area.width >= host.minimumWidth*3
    readonly property bool halves: area.height >= host.minimumHeight*2
    width: rack.implicitWidth + padding*2
    height: rack.implicitHeight + padding*2
    x: parent.width-width-9
    y: parent.height
    padding: 14
    margins: 6
    background: PanelSurface {}
    contentItem: Row {
        id: rack
        spacing: 14
        Repeater {
            model: [
                [Qt.rect(0,0,.5,1),Qt.rect(.5,0,.5,1)],
                [Qt.rect(0,0,2/3,1),Qt.rect(2/3,0,1/3,1)],
                [Qt.rect(0,0,1/3,1),Qt.rect(1/3,0,1/3,1),Qt.rect(2/3,0,1/3,1)],
                [Qt.rect(0,0,.5,.5),Qt.rect(.5,0,.5,.5),Qt.rect(0,.5,.5,.5),Qt.rect(.5,.5,.5,.5)]
            ]
            delegate: Item {
                id: layout
                required property var modelData
                required property int index
                visible: !index || (index===3 ? picker.halves : picker.thirds)
                width: 78; height: 52
                Repeater {
                    model: layout.modelData
                    delegate: Button {
                        id: zone
                        required property rect modelData
                        x: modelData.x*layout.width+1; y: modelData.y*layout.height+1
                        width: modelData.width*layout.width-2; height: modelData.height*layout.height-2
                        Accessible.name: qsTr("Tile window")
                        background: Rectangle {
                            radius: 4
                            color: zone.hovered || zone.visualFocus ? picker.theme.primary : picker.theme.surfaceHover
                            border.color: zone.hovered ? picker.theme.accent : picker.theme.textDim
                        }
                        onClicked: { picker.close(); Shell.tileWindow(picker.host,modelData) }
                    }
                }
            }
        }
        HoverHandler { id: hot }
    }
    Timer { running: picker.visible && !picker.hovering && !hot.hovered; interval: 420; onTriggered: picker.close() }
    Connections { target: picker.host; function onVisibilityChanged() { picker.close() } }
}
