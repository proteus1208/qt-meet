import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

RowLayout {
    id:root
    property string text:""
    readonly property bool valid:!text || !isNaN(Date.fromLocaleString(Qt.locale("en_US"),"2000-"+text,"yyyy-MM-dd").getTime())
    ActionButton {
        Layout.fillWidth:true
        objectName:"chooseBirthday"
        glyph:"calendar"
        text:root.text && root.valid ? Qt.formatDate(new Date(2000,Number(root.text.slice(0,2))-1,Number(root.text.slice(3)),12),"MMM d") : qsTr("Birthday")
        onClicked:calendar.open()
    }
    ActionButton { visible:!!root.text; glyph:"close"; kind:"quiet"; hint:qsTr("Clear birthday"); onClicked:root.text="" }
    AppDialog {
        id:calendar; objectName:"birthdayCalendar"; parent:Overlay.overlay; anchors.centerIn:parent
        title:qsTr("Birthday"); closeOnly:true; width:Math.min(parent.width-24,360)
        onAboutToShow:month.currentIndex=root.text ? Number(root.text.slice(0,2))-1 : new Date().getMonth()
        contentItem:ColumnLayout {
            spacing:10
            ChoiceBox { id:month; Layout.fillWidth:true; model:Array.from({length:12},(_,i)=>Qt.formatDate(new Date(2000,i,1),"MMMM")) }
            GridLayout {
                columns:7; Layout.fillWidth:true; uniformCellWidths:true; columnSpacing:3; rowSpacing:4
                Repeater {
                    model:31
                    ActionButton {
                        required property int index
                        readonly property string dateKey:Qt.formatDate(new Date(2000,month.currentIndex,index+1,12),"MM-dd")
                        visible:index<new Date(2000,month.currentIndex+1,0).getDate()
                        Layout.fillWidth:true; Layout.preferredWidth:36; implicitHeight:36; padding:0
                        kind:root.text===dateKey ? "primary":"quiet"; text:String(index+1)
                        onClicked:{root.text=dateKey;calendar.close()}
                    }
                }
            }
            Label { Layout.fillWidth:true; text:qsTr("People on this network will receive a reminder on your birthday. Only the month and day are saved."); color:calendar.dialogTheme.textMuted; wrapMode:Text.Wrap }
        }
    }
}
