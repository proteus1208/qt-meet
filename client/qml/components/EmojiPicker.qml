import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMeet
import "../theme"
import "Emoji.js" as Emoji

Popup {
    id: picker
    objectName: "emojiPicker"
    signal picked(string symbol)
    readonly property Theme theme: Theme {}
    readonly property var titles: [qsTr("Recently used"),qsTr("Smileys & emotion"),qsTr("People & gestures"),
        qsTr("Animals & nature"),qsTr("Food & drink"),qsTr("Travel & places"),qsTr("Activities"),
        qsTr("Objects"),qsTr("Symbols"),qsTr("Flags")]
    property bool allowCustom: false
    readonly property var custom: allowCustom ? Session.account.emoji || [] : []
    property int category: 1
    property var recent: []
    readonly property string query: search.text.trim()
    width: 332
    height: Math.min(440, Math.max(260, (Overlay.overlay?.height || 600) - 102))
    padding: picker.theme.gap
    margins: 8
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
    onOpened: search.forceActiveFocus()
    onClosed: search.clear()
    function copySymbol(symbol) {
        Shell.copyText(Emoji.portable(symbol))
        feedback.restart()
    }
    Timer { id: feedback; interval: 1200 }
    function choose(entry) {
        if (!entry) return
        recent = [entry].concat(recent.filter(value => value !== entry)).slice(0, 28)
        close()
        picked(entry.split(" ")[0])
    }

    background: PanelSurface {
        radius: 18
        color: picker.theme.surface
        border.color: picker.theme.border
    }
    contentItem: ColumnLayout {
        spacing: picker.theme.gapSm
        Field {
            id: search
            objectName: "emojiSearch"
            Layout.fillWidth: true
            implicitHeight: 40
            glyph: "search"
            placeholderText: qsTr("Search emoji")
            Accessible.name: placeholderText
            rightPadding: clear.visible ? 38 : 12
            onAccepted: picker.choose(grid.model[0])
            Keys.onDownPressed: if (grid.count) grid.forceActiveFocus()
            ActionButton {
                id: clear
                visible: search.text.length > 0
                anchors.right: parent.right
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 32
                glyph: "close"
                kind: "quiet"
                hint: qsTr("Clear search")
                onClicked: { search.clear(); search.forceActiveFocus() }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 2
            Repeater {
                model: ["clock", "emoji", "hand", "leaf", "cup", "plane", "play", "file", "heart", "pin"]
                delegate: ActionButton {
                    required property string modelData
                    required property int index
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.minimumWidth: 1
                    iconSize: 17
                    padding: 0
                    implicitHeight: 35
                    objectName: "emojiTab-" + modelData
                    glyph: modelData
                    hint: picker.titles[index]
                    kind: !picker.query && index === picker.category ? "selected" : "quiet"
                    onClicked: {
                        search.clear()
                        picker.category = index
                        search.forceActiveFocus()
                    }
                }
            }
        }
        Label {
            Layout.leftMargin: 5
            text: feedback.running ? qsTr("Copied shortcode") : picker.query ? qsTr("Search results") : picker.titles[picker.category]
            color: picker.theme.textMuted
            font.pixelSize: 13
            font.weight: Font.DemiBold
        }
        GridView {
            id: grid
            objectName: "emojiGrid"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            reuseItems: true
            cellWidth: Math.floor((width - 6) / 7)
            cellHeight: 40
            boundsBehavior: Flickable.StopAtBounds
            model: !picker.visible ? [] : picker.query ? Emoji.customEntries(picker.custom,picker.query).concat(Emoji.search(picker.query))
                : picker.category === 0 ? picker.recent : picker.category===1 && picker.custom.length
                ? Emoji.customEntries(picker.custom,"").concat(Emoji.groups[0]) : Emoji.groups[picker.category - 1]
            onModelChanged: { currentIndex = 0; positionViewAtBeginning() }
            keyNavigationEnabled: true
            activeFocusOnTab: true
            Keys.onReturnPressed: picker.choose(model[currentIndex])
            Keys.onEnterPressed: picker.choose(model[currentIndex])
            Keys.onEscapePressed: picker.close()
            ScrollBar.vertical: ChatScrollBar {}
            Label {
                anchors.centerIn: parent
                visible: !grid.count
                text: picker.query ? qsTr("No matching emoji") : qsTr("Your recent emoji will appear here")
                color: picker.theme.textDim
            }
            delegate: Button {
                id: cell
                required property string modelData
                readonly property int separator: modelData.indexOf(" ")
                objectName: "emoji-" + text
                width: grid.cellWidth
                height: grid.cellHeight
                focusPolicy: Qt.NoFocus
                text: modelData.slice(0, separator)
                Accessible.name: modelData.slice(separator + 1)
                ToolTip.text: Accessible.name
                ToolTip.visible: hovered && !down
                ToolTip.delay: 650
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                background: Rectangle {
                    radius: picker.theme.radiusSm
                    color: cell.hovered || (grid.activeFocus && cell.GridView.isCurrentItem)
                           ? picker.theme.accentSoft : "transparent"
                }
                contentItem: Item {
                    Image {
                        width: 26; height: 26
                        anchors.centerIn: parent
                        source: Emoji.source(cell.text,picker.custom)
                        asynchronous: true
                        scale: cell.hovered ? 1.12 : 1
                        Behavior on scale { NumberAnimation { duration: 105 } }
                    }
                }
                PressFeedback { ink: picker.theme.accent }
                TapHandler { acceptedButtons: Qt.RightButton; onTapped: picker.copySymbol(cell.text) }
                onClicked: picker.choose(modelData)
            }
        }
    }
}
