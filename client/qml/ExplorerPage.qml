import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import QtMultimedia
import QtMeet
import "components"
import "theme"

Item {
    id: page
    readonly property Theme theme: Theme {}
    readonly property var selected: Explorer.selection
    readonly property bool previewing: selected.row !== undefined
    FileDialog {
        id: localFile
        title: qsTr("Open local media")
        nameFilters: [qsTr("Media (*.mp4 *.mkv *.webm *.mov *.avi *.mp3 *.wav *.flac *.m4a)"), qsTr("All files (*)")]
        onAccepted: Explorer.openMedia(selectedFile)
    }

    Rectangle {
        id: sidebar
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: Math.min(244, page.width * 0.24)
        color: page.theme.surface
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 14
            spacing: page.theme.gapLg
            Label {
                Layout.topMargin: 14
                Layout.leftMargin: 10
                text: qsTr("Folders")
                font.pixelSize: 21
                font.weight: Font.DemiBold
            }
            ListView {
                objectName: "folderTree"
                Layout.fillHeight: true
                Layout.fillWidth: true
                clip: true
                reuseItems: true
                spacing: 3
                model: Explorer.folderTree
                ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    id: branch
                    required property var modelData
                    width: ListView.view.width
                    height: 43
                    leftPadding: Math.min(52, 4 + modelData.depth * 15)
                    rightPadding: 8
                    PressFeedback { ink: page.theme.accent; radius: 9 }
                    background: Rectangle {
                        radius: 9
                        color: branch.modelData.path === Explorer.currentPath ? page.theme.accentSoft :
                               branch.hovered ? page.theme.surfaceAlt : "transparent"
                    }
                    contentItem: RowLayout {
                        spacing: 6
                        ToolButton {
                            PressFeedback { ink: page.theme.accent; radius: 5 }
                            Layout.preferredWidth: 23
                            background: Rectangle { radius: 5; color: parent.hovered ? page.theme.surfaceHover : "transparent" }
                            enabled: branch.modelData.expandable
                            text: enabled ? (branch.modelData.expanded ? "▾" : "▸") : ""
                            Accessible.name: qsTr("Expand or collapse")
                            onClicked: Explorer.toggleFolder(branch.modelData.path)
                        }
                        Glyph { name: "folder"; color: page.theme.accent; size: 18 }
                        Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            text: branch.modelData.name
                            font.weight: Font.Medium
                        }
                    }
                    onClicked: Explorer.openPath(modelData.path)
                }
            }
        }
    }
    ColumnLayout {
        anchors.left: sidebar.right
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 22
        spacing: 14
        RowLayout {
            Layout.fillWidth: true
            ActionButton { glyph: "back"; hint: qsTr("Up"); enabled: Explorer.canGoUp && !Explorer.busy; onClicked: Explorer.goUp() }
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 8
                text: Explorer.currentPath === "/" ? qsTr("Server library") : Explorer.currentPath
                textFormat: Text.PlainText
                elide: Text.ElideLeft
                font.pixelSize: 20
                font.weight: Font.DemiBold
            }
            ActionButton { glyph: "refresh"; hint: qsTr("Refresh"); enabled: !Explorer.busy; onClicked: Explorer.refresh() }
            ActionButton { text: qsTr("Local media"); glyph: "play"; kind: "primary"; onClicked: localFile.open() }
        }
        ListView {
            id: files
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.minimumHeight: 84
            model: Explorer.files
            clip: true
            reuseItems: true
            spacing: page.theme.gapXs
            ScrollBar.vertical: ScrollBar {}
            Label {
                anchors.centerIn: parent
                visible: !files.count
                text: Explorer.busy ? qsTr("Loading…") : qsTr("No files in this folder")
                color: page.theme.textMuted
            }
            delegate: ItemDelegate {
                id: row
                required property var model
                required property int index
                width: files.width
                height: 62
                enabled: !Explorer.busy
                padding: page.theme.gap
                PressFeedback { ink: page.theme.accent }
                background: Rectangle {
                    radius: page.theme.radiusSm
                    color: page.selected.row === row.index ? page.theme.accentSoft
                           : row.hovered || row.visualFocus ? page.theme.surfaceHover : page.theme.surface
                }
                contentItem: RowLayout {
                    spacing: 14
                    Glyph {
                        name: row.model.isDir ? "folder" : row.model.mime.startsWith("image/") ? "image"
                              : row.model.mime.startsWith("audio/") ? "music" : row.model.isPlayable ? "video" : "file"
                        color: page.theme.accent
                        size: 23
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            Layout.fillWidth: true
                            text: row.model.name
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            font.weight: Font.DemiBold
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: !row.model.isDir
                            text: page.theme.formatBytes(row.model.size) + "   ·   " + row.model.mime
                            elide: Text.ElideRight
                            color: page.theme.textMuted
                            font.pixelSize: 12
                        }
                    }
                    ActionButton {
                        visible: row.model.isPlayable
                        hint: qsTr("Play")
                        glyph: "play"
                        kind: "quiet"
                        onClicked: Explorer.openEntry(row.index)
                    }
                    ActionButton {
                        glyph: row.model.isDir ? "arrow" : "download"
                        kind: "quiet"
                        hint: row.model.isDir ? qsTr("Open") : qsTr("Save to Downloads")
                        onClicked: row.model.isDir ? Explorer.openEntry(row.index) : Explorer.downloadEntry(row.index)
                    }
                }
                onClicked: model.isDir ? Explorer.openEntry(index) : Explorer.viewEntry(index)
                onDoubleClicked: if (model.isPlayable) Explorer.openEntry(index)
            }
        }
        Rectangle {
            visible: page.previewing
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(page.height * 0.47, 410)
            radius: 15
            color: page.theme.surface
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: page.theme.gap
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        elide: Text.ElideMiddle
                        text: (page.selected.name || "") + (page.selected.pdf ? qsTr("   ·   Page 1") : "")
                        textFormat: Text.PlainText
                        font.weight: Font.DemiBold
                    }
                    ActionButton {
                        visible: !!page.selected.playable
                        glyph: "play"; text: qsTr("Play"); kind: "primary"; implicitHeight: 34
                        onClicked: Explorer.openEntry(page.selected.row)
                    }
                    ActionButton {
                        kind: "quiet"; glyph: "close"; hint: qsTr("Close preview"); implicitHeight: 34
                        onClicked: Explorer.selectEntry(-1)
                    }
                }
                Item {
                    Layout.fillHeight: true
                    Layout.fillWidth: true
                    Image {
                        id: cover
                        objectName: "filePreview"
                        anchors.fill: parent
                        source: page.selected.image || ""
                        asynchronous: true
                        fillMode: Image.PreserveAspectFit
                    }
                    VideoSurface { id: output; anchors.fill: parent }
                    MediaPlayer {
                        id: motion
                        objectName: "previewPlayer"
                        source: page.visible && page.selected.video ? page.selected.video : ""
                        videoOutput: output
                        loops: MediaPlayer.Infinite
                        autoPlay: true
                    }
                    Label {
                        anchors.centerIn: parent
                        visible: cover.status !== Image.Ready && !motion.hasVideo
                        text: page.selected.loading || motion.mediaStatus === MediaPlayer.LoadingMedia ? qsTr("Loading…")
                              : page.selected.bytes > 33554432 ? qsTr("Download to view this large file")
                              : qsTr("No preview available")
                        color: page.theme.textMuted
                    }
                }
            }
        }
        TransferStrip { Layout.fillWidth: true }
    }
}
