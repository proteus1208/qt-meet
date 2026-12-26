import QtQuick
import QtQuick.Controls
import QtMeet

AppDialog {
    id:panel
    property var entries:[]
    anchors.centerIn:parent; parent:Overlay.overlay
    width:Math.min(760,parent.width-32); height:Math.min(630,parent.height-32)
    closeOnly:true
    contentItem:NoticeBoard {
        id:board; awards:true; provider:Session; notices:panel.entries
        onDownload:entry=>Chat.downloadNotice(entry.asset,entry.name)
        onGallery:(items,index)=>{ enlarged.source=items[index].url; viewer.open() }
    }
    AppDialog {
        id:viewer; anchors.centerIn:parent; parent:Overlay.overlay
        width:parent.width-40; height:parent.height-40; closeOnly:true
        contentItem:Image { id:enlarged; asynchronous:true; fillMode:Image.PreserveAspectFit }
    }
}
