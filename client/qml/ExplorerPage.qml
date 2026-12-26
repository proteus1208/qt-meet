import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import QtMeet
import "components"
import "theme"

Item {
    id: page
    readonly property Theme theme: Theme {}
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
        width: Math.min(page.width*0.43,Math.max(148,page.treeWidth))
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
                MiddleScroll { view:folderTreeView }
                id:folderTreeView; objectName: "folderTree"
                Layout.rightMargin:-13
                Layout.fillHeight: true
                Layout.fillWidth: true
                clip: true
                reuseItems: true
                spacing: 3
                model: ListModel { id: treeNodes }
                // Changing a QVariantList model resets ListView to row zero.
                // Update just the changed branches and preserve the visual offset.
                function syncTree() {
                    const offset = contentY-originY
                    const rows = Explorer.folderTree
                    let common=0
                    while (common<rows.length && common<treeNodes.count &&
                           treeNodes.get(common).path===rows[common].path) {
                        const old=treeNodes.get(common), next=rows[common]
                        if (old.expandable!==next.expandable || old.expanded!==next.expanded)
                            treeNodes.set(common,next)
                        ++common
                    }
                    let tail=0
                    while (tail+common<rows.length && tail+common<treeNodes.count) {
                        const old=treeNodes.get(treeNodes.count-1-tail), next=rows[rows.length-1-tail]
                        if (old.path!==next.path || old.expanded!==next.expanded || old.expandable!==next.expandable) break
                        ++tail
                    }
                    if (treeNodes.count>common+tail) treeNodes.remove(common,treeNodes.count-common-tail)
                    for (let i=common;i<rows.length-tail;++i) treeNodes.insert(i,rows[i])
                    forceLayout()
                    contentY=originY+Math.max(0,Math.min(offset,contentHeight-height))
                }
                Component.onCompleted: syncTree()
                Connections { target: Explorer; function onTreeChanged() { folderTreeView.syncTree() } }
                ScrollBar.vertical: ChatScrollBar {}
                delegate: ItemDelegate {
                    id: branch
                    required property var model
                    readonly property var modelData: model
                    objectName: 'branch-'+model.path
                    width: ListView.view.width-13
                    height: 43
                    topPadding:0; bottomPadding:0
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
                            padding:0; topInset:0; bottomInset:0
                            PressFeedback { ink: page.theme.accent; radius: 5 }
                            Layout.preferredWidth: 23
                            background: Rectangle { radius: 5; color: parent.hovered ? page.theme.surfaceHover : "transparent" }
                            enabled: branch.modelData.expandable
                            Layout.alignment:Qt.AlignVCenter
                            Layout.preferredHeight:28
                            contentItem:Item {
                                Glyph {
                                    visible:branch.modelData.expandable; anchors.centerIn:parent
                                    name:"next"; size:16; color:page.theme.textMuted
                                    rotation:branch.modelData.expanded ? 90 : 0
                                    Behavior on rotation { NumberAnimation { duration:130 } }
                                }
                            }
                            Accessible.name: qsTr("Expand or collapse")
                            onClicked: Explorer.toggleFolder(branch.modelData.path)
                        }
                        Glyph { name: "folder"; color: page.theme.accent; size: 18; Layout.alignment:Qt.AlignVCenter }
                        Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            verticalAlignment:Text.AlignVCenter; topPadding:0; bottomPadding:0
                            text: branch.modelData.name
                            font.weight: Font.DemiBold
                            Layout.alignment:Qt.AlignVCenter
                        }
                    }
                    onClicked: Explorer.selectFolder(modelData.path)
                }
            }
        }
    }
    property real treeWidth:244
    PaneHandle {
        anchors.left:sidebar.right; anchors.top:parent.top; anchors.bottom:parent.bottom; width:1
        paneWidth:sidebar.width
        onResized:value=>page.treeWidth=Math.min(page.width*.43,Math.max(148,value))
        onReset:page.treeWidth=244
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
        Field {
            id:filter; glyph:"search"; objectName:"folderSearch"; Layout.fillWidth:true
            placeholderText:qsTr("Search this folder")
            onTextChanged:debounce.restart()
            Keys.onEscapePressed:clear()
            Timer { id:debounce; interval:130; onTriggered:files.reload() }
        }
        GridView {
            MiddleScroll { view:files }
            id:files
            objectName:"folderTiles"
            Layout.fillWidth:true; Layout.fillHeight:true; Layout.minimumHeight:84
            clip:true; cellHeight:173; cacheBuffer:0
            cellWidth:Math.max(100,Math.floor((width-8)/Math.max(1,Math.floor((width-8)/168))))
            function reload() { model=Explorer.folderRows(filter.text); currentIndex=-1; positionViewAtBeginning() }
            Keys.onReturnPressed: if(currentIndex>=0) Explorer.openEntry(model[currentIndex].row)
            Keys.onEnterPressed: if(currentIndex>=0) Explorer.openEntry(model[currentIndex].row)
            Component.onCompleted:reload()
            Connections {
                target:Explorer
                function onFolderChanged() { files.reload() }
                function onCurrentPathChanged() { filter.clear(); files.reload() }
            }
            ScrollBar.vertical: ChatScrollBar {}
            Label {
                anchors.centerIn:parent
                visible:!files.count
                text:Explorer.busy ? qsTr("Loading…") : filter.text ? qsTr("No matches") : qsTr("No files in this folder")
                color:page.theme.textMuted
            }
            delegate:Item {
                id:tile
                required property int index
                required property var modelData
                width:files.cellWidth; height:files.cellHeight
                readonly property bool inView:visible && y+height>files.contentY && y<files.contentY+files.height
                Timer {
                    running:tile.inView && !tile.modelData.isDir && !Explorer.busy
                    interval:180
                    onTriggered:thumb.source=Explorer.thumbnail(tile.modelData.row)
                }
                Connections {
                    target:Explorer
                    function onThumbnailReady(key,url) { if(key===tile.modelData.key) thumb.source=url }
                }
                ItemDelegate {
                    id:card
                    anchors.fill:parent; anchors.margins:5
                    enabled:!Explorer.busy; padding:10
                    background:Rectangle {
                        color:files.currentIndex===tile.index ? page.theme.accentSoft : card.hovered ? page.theme.surfaceHover : page.theme.surface
                        radius:page.theme.radius; border.color:files.currentIndex===tile.index ? page.theme.accent : page.theme.border
                    }
                    contentItem: ColumnLayout {
                        spacing:4
                        Item {
                            Layout.fillWidth:true; Layout.fillHeight:true
                            Image {
                                id:thumb; anchors.fill:parent; asynchronous:true; sourceSize.width:360
                                fillMode:Image.PreserveAspectFit
                            }
                            Glyph {
                                anchors.centerIn:parent; visible:thumb.status!==Image.Ready
                                name:tile.modelData.isDir ? "folder" : tile.modelData.isPlayable ? "play" : "file"
                                color:page.theme.accent; size:46
                            }
                            ActionButton {
                                visible:!tile.modelData.isDir && (card.hovered || hovered || pressed)
                                anchors.right:parent.right; anchors.top:parent.top
                                glyph:"download"; implicitHeight:32; hint:qsTr("Save to Downloads")
                                onClicked:Explorer.downloadEntry(tile.modelData.row)
                            }
                        }
                        Label {
                            Layout.fillWidth:true; text:tile.modelData.name; textFormat:Text.PlainText
                            font.weight:Font.DemiBold; elide:Text.ElideMiddle; horizontalAlignment:Text.AlignHCenter
                        }
                        Label {
                            Layout.fillWidth:true; text:tile.modelData.isDir ? qsTr("Folder") : page.theme.formatBytes(tile.modelData.size)
                            color:page.theme.textMuted; font.pixelSize:12; horizontalAlignment:Text.AlignHCenter
                        }
                    }
                    objectName:"fileTile-"+tile.modelData.row
                    onClicked: { files.currentIndex=tile.index; files.forceActiveFocus() }
                    onDoubleClicked: Explorer.openEntry(tile.modelData.row)
                }
            }
        }
        TransferStrip { Layout.fillWidth: true }
    }
}
