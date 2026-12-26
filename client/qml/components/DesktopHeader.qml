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
    property string adminTitle: qsTr("Server administration")
    property bool session: false
    property bool multimedia: false
    property var notices: []
    readonly property string noticeId: notices[ticker.current]?.id || ""
    property string symbol: "video"
    property alias tools: toolsRow.data
    property bool maxHovered: false
    property bool maxPressed: false
    readonly property Theme theme: Theme {}
    readonly property bool windows: Qt.platform.os === "windows"
    readonly property bool maximized: host.visibility === Window.Maximized
    readonly property real buttonWidth: 46
    readonly property real controlsWidth: buttons.width + toolsRow.width + 10
    readonly property real announcementLeft:announcement.visible ? announcement.mapToItem(bar,0,0).x : -1
    readonly property real announcementRight:announcementLeft+announcement.width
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
            Layout.fillWidth: !bar.admin && !ticker.visible
            color: bar.ink
            textFormat: Text.PlainText
            font.pixelSize: bar.session ? 14 : 16
            font.weight: Font.DemiBold
            elide: Text.ElideMiddle
        }
        ActionButton {
            id:announcement
            objectName:"headerNoticeButton"; visible:ticker.visible
            glyph:"announce"; ink:"#f04b5d"; kind:"quiet"; implicitHeight:32
            // Reserve both counters at their longest width. Going from 9 to 10
            // must not resize or restart the ticker.
            Layout.preferredWidth:64+18*String(bar.notices.length).length
            text:(ticker.current+1)+"/"+bar.notices.length
            hint:qsTr("Read notice"); onClicked:bar.host.readNotice(bar.noticeId)
        }
        Item {
            id: ticker
            objectName: "headerAnnouncement"
            Layout.fillWidth:true
            Layout.minimumWidth:0
            Layout.preferredHeight:bar.height
            visible:bar.notices.length>0
            clip:true
            property int current: 0
            readonly property string titles: JSON.stringify(bar.notices.map(n=>[n.id,n.title]))
            readonly property real overflow: Math.max(0,banner.implicitWidth+32-width)
            readonly property real startX: overflow>0 ? 16 : (width-banner.implicitWidth)/2
            readonly property bool playing:visible && width>0 && bar.host.visibility!==Window.Minimized
            function reflow() {
                dwell.stop()
                trailing.stop()
                pan.stop()
                swap.stop()
                banner.y=0
                banner.x=startX
                if (playing && (overflow>0 || bar.notices.length>1)) dwell.restart()
            }
            onWidthChanged: Qt.callLater(reflow)
            onPlayingChanged: Qt.callLater(reflow)
            onTitlesChanged: { current=0; Qt.callLater(reflow) }
            Label {
                id: banner
                objectName: "noticeHeadline"
                height: ticker.height
                verticalAlignment: Text.AlignVCenter
                text: bar.notices[ticker.current]?.title || ""
                textFormat: Text.PlainText
                font.pixelSize: 14
                font.weight: Font.Medium
                color: bar.ink
            }
            // Measure only after the layout has settled. A hidden header has
            // zero width, which would otherwise add a spurious pan to short titles.
            Timer {
                id:dwell
                interval:1500
                onTriggered:{
                    if (!ticker.playing) return
                    if (ticker.overflow<=0) {
                        if (bar.notices.length>1) trailing.restart()
                        return
                    }
                    pan.to=ticker.startX-ticker.overflow
                    pan.duration=Math.max(1,Math.round(ticker.overflow*1000/65))
                    pan.restart()
                }
            }
            NumberAnimation {
                id:pan; target:banner; property:"x"
                onFinished:if (ticker.playing) trailing.restart()
            }
            Timer {
                id:trailing; interval:1500
                onTriggered:if (ticker.playing) swap.restart()
            }
            SequentialAnimation {
                id:swap
                NumberAnimation { target:banner; property:"y"; to:-ticker.height; duration:230; easing.type:Easing.InQuad }
                ScriptAction { script: {
                    ticker.current=(ticker.current+1)%Math.max(1,bar.notices.length)
                    banner.x=ticker.startX
                    banner.y=ticker.height
                } }
                NumberAnimation { target:banner; property:"y"; to:0; duration:250; easing.type:Easing.OutCubic }
                onFinished:Qt.callLater(ticker.reflow)
            }
            Repeater {
                model: ticker.visible ? 2 : 0
                Rectangle {
                    required property int index
                    width:Math.min(16,ticker.width/5); height:ticker.height
                    x:index ? ticker.width-width : 0
                    rotation:index ? 180 : 0
                    gradient:Gradient {
                        orientation:Gradient.Horizontal
                        GradientStop { position:0; color:bar.color }
                        GradientStop { position:0.5; color:Qt.alpha(bar.color,0.5) }
                        GradientStop { position:1; color:Qt.alpha(bar.color,0) }
                    }
                }
            }
        }
        Rectangle { visible: bar.admin; width: 1; height: 16; color: bar.theme.border }
        Label { visible: bar.admin; Layout.fillWidth: true; text: bar.adminTitle; elide: Text.ElideRight; color: bar.theme.dark ? "#d2e5ff" : bar.theme.textMuted }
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
