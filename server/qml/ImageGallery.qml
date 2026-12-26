import QtQuick
import QtQuick.Controls

ApplicationWindow {
    id:gallery
    property bool video:false
    required property var playlist
    required property int playlistIndex
    readonly property bool full:visibility===Window.FullScreen
    title:playlist[playlistIndex]?.name||""
    color:"#101216"
    width:960; height:680; minimumWidth:480; minimumHeight:310
    function toggleFull() { if (full) showNormal(); else showFullScreen() }
    function playAt(index) { playlistIndex=(index+playlist.length)%playlist.length }
    Shortcut { enabled:!gallery.video; sequence:"Escape"; onActivated:gallery.full ? gallery.showNormal() : gallery.close() }
    Loader {
        anchors.fill:parent
        sourceComponent:gallery.video ? player : photo
    }
    Component {
        id:photo
        ImageView { mediaName:gallery.title; sourceUrl:gallery.playlist[gallery.playlistIndex].url }
    }
    Component {
        id:player
        PlayerPage { mediaName:gallery.title; sourceUrl:gallery.playlist[gallery.playlistIndex].url }
    }
    onClosing:destroy()
}
