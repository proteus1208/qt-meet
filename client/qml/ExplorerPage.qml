import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import QtMeet
import "components"

SectionPage {
    id: page
    title: qsTr("Files")
    subtitle: Explorer.busy ? qsTr("Loading…") : qsTr("Server library   %1").arg(Explorer.currentPath)
    symbol: "folder"
    emptyTitle: Explorer.busy ? qsTr("Loading files…") : qsTr("No files here")
    emptyBody: Explorer.canGoUp ? qsTr("Go up to browse the parent folder.")
                               : qsTr("Shared files appear here when the server hosts a folder.")
    model: Explorer.files
    property FileDialog picker: FileDialog {
        id: localFile
        title: qsTr("Open local media")
        nameFilters: [qsTr("Media (*.mp4 *.mkv *.webm *.mov *.avi *.mp3 *.wav *.flac *.m4a)"), qsTr("All files (*)")]
        onAccepted: Explorer.openMedia(selectedFile)
    }
    actions: [
        ActionButton { text: qsTr("Up"); glyph: "back"; enabled: Explorer.canGoUp && !Explorer.busy; onClicked: Explorer.goUp() },
        ActionButton { glyph: "refresh"; hint: qsTr("Refresh"); enabled: !Explorer.busy; onClicked: Explorer.refresh() },
        ActionButton { text: qsTr("Open local media"); glyph: "play"; kind: "primary"; onClicked: localFile.open() }
    ]
    delegate: ItemDelegate {
        id: row
        required property var model
        required property int index
        width: ListView.view.width
        height: 73
        padding: 16
        enabled: !Explorer.busy
        background: Rectangle { color: row.hovered || row.visualFocus ? page.theme.surfaceAlt : page.theme.surface; radius: 12 }
        contentItem: RowLayout {
            spacing: 15
            Glyph { name: row.model.isDir ? "folder" : row.model.isPlayable ? "video" : "file"; color: page.theme.accent; size: 24 }
            ColumnLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: row.model.name
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    font.weight: Font.DemiBold
                }
                Label {
                    visible: !row.model.isDir
                    text: page.theme.formatBytes(row.model.size) + "   " + row.model.mime
                    color: page.theme.textMuted
                    font.pixelSize: 12
                }
            }
            ActionButton {
                visible: !row.model.isDir
                text: qsTr("Download")
                glyph: "download"
                kind: "quiet"
                onClicked: Explorer.downloadEntry(row.index)
            }
            ActionButton {
                visible: row.model.isDir || row.model.isPlayable
                text: row.model.isDir ? qsTr("Open") : qsTr("Play")
                glyph: row.model.isDir ? "arrow" : "play"
                onClicked: Explorer.openEntry(row.index)
            }
        }
        onClicked: Explorer.openEntry(index)
    }
}
