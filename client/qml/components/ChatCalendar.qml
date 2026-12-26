import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AppDialog {
    id: calendar
    objectName: "chatCalendar"
    required property var conversation
    property var dates: ({})
    property var months: []
    property string origin
    property int position: 0
    readonly property string month: months[position] || "2000-01"
    readonly property date first: new Date(Number(month.slice(0,4)),Number(month.slice(5,7))-1,1,12)
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(390,parent.width-24)
    title: qsTr("Jump to date")
    closeOnly: true
    function showDate(day) {
        origin=day
        conversation.browseHistory()
    }
    Connections {
        target:calendar.conversation
        function onCalendarReady(data) {
            calendar.dates=data
            calendar.months=Array.from(new Set(Object.keys(data).sort().map(key=>key.slice(0,7))))
            calendar.position=Math.max(0,calendar.months.indexOf(calendar.origin.slice(0,7)))
            calendar.open()
        }
    }
    contentItem: ColumnLayout {
        spacing:8
        RowLayout {
            visible:calendar.months.length>0
            ActionButton { kind:"quiet"; text:"‹"; enabled:calendar.position>0; onClicked:calendar.position-- }
            Label {
                Layout.fillWidth:true; horizontalAlignment:Text.AlignHCenter
                text:Qt.formatDate(calendar.first,"MMMM yyyy"); color:calendar.dialogTheme.text; font.weight:Font.DemiBold
            }
            ActionButton { kind:"quiet"; text:"›"; enabled:calendar.position+1<calendar.months.length; onClicked:calendar.position++ }
        }
        Label { visible:!calendar.months.length; text:qsTr("No messages available") }
        GridLayout {
            visible:calendar.months.length>0; columns:7
            Layout.fillWidth:true; uniformCellWidths:true; columnSpacing:3; rowSpacing:4
            Repeater {
                model:7
                Label {
                    required property int index
                    Layout.fillWidth:true; horizontalAlignment:Text.AlignHCenter
                    text:Qt.formatDate(new Date(2024,0,index+1),"ddd"); font.pixelSize:12; color:calendar.dialogTheme.textMuted
                }
            }
            Repeater {
                model:42
                Rectangle {
                    required property int index
                    readonly property date day:new Date(calendar.first.getFullYear(),calendar.first.getMonth(),1+index-(calendar.first.getDay()+6)%7,12)
                    readonly property string key:Qt.formatDate(day,"yyyy-MM-dd")
                    readonly property bool usable:!!calendar.dates[key] && key.startsWith(calendar.month)
                    objectName:"calendar-"+key
                    Layout.fillWidth:true; implicitHeight:37; radius:10
                    enabled:usable
                    color:usable && key===calendar.origin ? calendar.dialogTheme.primary :
                          usable && hover.hovered ? calendar.dialogTheme.accentSoft : "transparent"
                    Label {
                        anchors.centerIn:parent; visible:parent.key.startsWith(calendar.month)
                        text:parent.day.getDate()
                        color:parent.usable ? parent.key===calendar.origin?"white":calendar.dialogTheme.accent : calendar.dialogTheme.textMuted
                        opacity:parent.usable?1:0.45; font.weight:parent.usable?Font.DemiBold:Font.Normal
                    }
                    HoverHandler { id:hover; cursorShape:Qt.PointingHandCursor }
                    TapHandler { onTapped:{ calendar.close(); calendar.conversation.visitPin(calendar.dates[parent.key]) } }
                }
            }
        }
    }
}
