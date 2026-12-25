import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme"

ColumnLayout {
    id: board
    required property var notices
    required property var provider
    property bool admin: false
    property bool busy: false
    readonly property bool narrow: width<560
    property string selectedId: ""
    readonly property var current: notices.find(n=>n.id===selectedId) || notices[0] || null
    readonly property var pictures: (current?.attachments || []).filter(a=>a.image)
    readonly property var files: (current?.attachments || []).filter(a=>!a.image)
    readonly property Theme theme: Theme {}
    signal edit(var entry)
    signal download(var entry)
    spacing: 14
    function select(id) {
        selectedId=id
        article.positionViewAtBeginning()
        const index=notices.findIndex(n=>n.id===id)
        if (index>=0) menu.positionViewAtIndex(index,ListView.Contain)
    }
    RowLayout {
        Layout.fillWidth: true
        Label {
            Layout.fillWidth: true
            text: board.admin ? qsTr("Published notices · %1").arg(board.notices.length) : qsTr("Notice board")
            font.pixelSize: board.admin ? 17 : 24
            font.weight: Font.DemiBold
            color: board.theme.text
        }
        ActionButton {
            visible: board.admin; enabled: !board.busy
            objectName: "newNotice"; text: qsTr("New notice"); glyph: "plus"; kind: "primary"
            onClicked: board.edit(null)
        }
    }
    Item {
        Layout.fillWidth: true; Layout.fillHeight: true
        visible: !board.notices.length
        Label {
            anchors.centerIn: parent
            color: board.theme.textMuted
            text: board.busy ? qsTr("Loading notices…") : qsTr("No notices yet")
        }
    }
    GridLayout {
        visible: !!board.current
        columns: board.narrow ? 1 : 3
        Layout.fillWidth: true; Layout.fillHeight: true; columnSpacing: 16; rowSpacing: 8
        ListView {
            id: menu
            Layout.preferredWidth: board.narrow ? 0 : Math.max(200,Math.min(310,board.width*0.32))
            Layout.preferredHeight: board.narrow ? Math.min(142,contentHeight) : 0
            Layout.fillWidth: board.narrow; Layout.fillHeight: !board.narrow
            clip: true; spacing: 4
            model: board.notices
            ScrollBar.vertical: ChatScrollBar { visible: size<1 }
            delegate: ItemDelegate {
                id: row
                required property var modelData
                width: menu.width; height: 80; padding: 12
                onClicked: board.select(modelData.id)
                background: Rectangle {
                    radius: 10
                    color: row.modelData.id===board.current?.id ? board.theme.accentSoft :
                           row.hovered ? board.theme.surfaceHover : board.theme.surface
                }
                contentItem: Column {
                    spacing: 4
                    Label {
                        width: parent.width; text: row.modelData.title; textFormat: Text.PlainText
                        font.weight: Font.DemiBold; maximumLineCount: 2; wrapMode: Text.Wrap
                        elide: Text.ElideRight; color: board.theme.text
                    }
                    Label {
                        text: row.modelData.updated_ms ? Qt.formatDateTime(new Date(Number(row.modelData.updated_ms)),"MMM d, yyyy  hh:mm") : qsTr("Announcement")
                        font.pixelSize: 12; color: board.theme.textMuted
                    }
                }
            }
        }
        Rectangle {
            Layout.fillHeight: !board.narrow; Layout.fillWidth: board.narrow
            implicitWidth: 1; implicitHeight: 1; color: board.theme.border
        }
        ListView {
            id: article
            objectName: "noticeArticle"
            Layout.fillWidth: true; Layout.fillHeight: true
            clip: true
            ScrollBar.vertical: ChatScrollBar { visible: size<1 }
            header: ColumnLayout {
                width: Math.max(1,article.width-22); spacing: 12
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true; font.pixelSize: 21; font.weight: Font.DemiBold
                        objectName: "articleTitle"
                        textFormat: Text.PlainText; text: board.current?.title || ""
                        color: board.theme.text; wrapMode: Text.Wrap
                    }
                    ActionButton {
                        objectName: "editNotice"
                        visible: board.admin; enabled: !board.busy
                        text: qsTr("Edit"); glyph: "edit"; kind: "secondary"
                        onClicked: board.edit(board.current)
                    }
                }
                Rectangle {
                    id: gallery
                    Layout.fillWidth: true; Layout.preferredHeight: Math.min(350,Math.max(175,width*0.54))
                    visible: board.pictures.length>0
                    radius: 12; color: "#121824"; clip: true
                    ListView {
                        id: carousel; objectName: "noticeCarousel"
                        anchors.fill: parent; orientation: ListView.Horizontal
                        snapMode: ListView.SnapOneItem; boundsBehavior: Flickable.StopAtBounds
                        model: board.visible ? board.pictures : []
                        highlightRangeMode: ListView.StrictlyEnforceRange
                        highlightMoveDuration: 380; highlightMoveVelocity: -1
                        onModelChanged: currentIndex=0
                        delegate: Image {
                            required property var modelData
                            width: carousel.width; height: carousel.height
                            asynchronous: true; sourceSize: Qt.size(1920,1200)
                            fillMode: Image.PreserveAspectFit
                            source: board.provider.noticeUrl(modelData.asset)
                        }
                    }
                    HoverHandler { id: over }
                    Timer {
                        running: gallery.visible && carousel.count>1 && !carousel.moving && !over.hovered
                        interval: 4500; repeat: true
                        onTriggered: carousel.currentIndex=(carousel.currentIndex+1)%carousel.count
                    }
                    Row {
                        anchors.bottom: parent.bottom; anchors.bottomMargin: 8; anchors.horizontalCenter: parent.horizontalCenter
                        visible: carousel.count>1; spacing: 10
                        ActionButton {
                            glyph: "back"; hint: qsTr("Previous picture"); implicitHeight: 32
                            onClicked: carousel.currentIndex=(carousel.currentIndex+carousel.count-1)%carousel.count
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter; text: (carousel.currentIndex+1)+" / "+carousel.count
                            color: "white"; style: Text.Outline; styleColor: "#202630"
                        }
                        ActionButton {
                            glyph: "next"; hint: qsTr("Next picture"); implicitHeight: 32
                            onClicked: carousel.currentIndex=(carousel.currentIndex+1)%carousel.count
                        }
                    }
                }
                TextEdit {
                    Layout.fillWidth: true; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
                    visible: !!text; text: board.current?.body || ""; textFormat: TextEdit.PlainText
                    color: board.theme.text; font.pixelSize: 15
                    font.family: Qt.platform.os==="windows" ? "Segoe UI" : Qt.application.font.family
                }
                Repeater {
                    model: board.files
                    ActionButton {
                        required property var modelData
                        Layout.fillWidth: true; alignLeft: true; kind: "secondary"
                        glyph: board.admin ? "folder" : "download"; text: modelData.name
                        hint: modelData.name; enabled: !board.admin
                        onClicked: board.download(modelData)
                    }
                }
                Item { Layout.preferredHeight: 14 }
            }
        }
    }
}
