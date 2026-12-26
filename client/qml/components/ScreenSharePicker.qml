import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme"

Popup {
    id: picker
    objectName: "sharePicker"
    required property var sessionCall
    property bool publishing:false
    signal publishRequested(string kind,int source,int priority,bool audio)
    readonly property Theme theme: Theme {}
    readonly property var modes: [qsTr("Balanced"), qsTr("Quality"), qsTr("Responsive")]
    readonly property var descriptions: [
        qsTr("Balance text clarity and motion as the connection changes."),
        qsTr("Keep source resolution. Uses more bandwidth and slows motion when needed."),
        qsTr("Keep scrolling and motion smooth. Fine detail may soften.")
    ]
    readonly property bool live: !publishing && sessionCall.screenSharing
    readonly property var desktop: sessionCall.desktopShare
    readonly property bool drawing: desktop.selecting
    readonly property bool hasArea: desktop.area.width > 0 && desktop.area.height > 0
    readonly property bool valid: kind === "window" ? choice > 0
                                  : kind === "display" ? displayIndex >= 0 && displayIndex < desktop.displays.length
                                  : kind === "area" ? hasArea : kind === "all" && desktop.displays.length > 0
    property string kind: "window"
    property int displayIndex: -1
    property int choice: -1
    property int mode: 0
    property bool withSound: false
    property bool excludeApp:true
    property int revision: 0
    readonly property bool compact: height<510 && !live
    readonly property var order: [1,0,2]
    readonly property bool showing: visible && !live && !drawing
    onKindChanged: { desktop.cancelPreviews(); grid.positionViewAtBeginning() }
    property var windows: []
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    width: Math.min(live ? 530 : 724, parent.width - 24)
    height: Math.min((live ? 306 : 606) + (omitCall.visible ? 38 : 0), parent.height - 24)
    padding: compact ? 12 : 19
    opacity: drawing ? 0 : 1
    closePolicy: drawing ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: PanelSurface { color: picker.theme.surface; radius: picker.theme.radius; border.color: picker.theme.border }
    Overlay.modal: Rectangle { color: picker.drawing ? "transparent" : "#87070b17" }
    Connections {
        target: picker.desktop
        function onLayoutChanged() {
            picker.revision++
            picker.displayIndex = -1
            if (picker.kind === "all") picker.kind = "display"
        }
        function onSelectingChanged() {
            if (!picker.drawing && picker.visible) {
                if (picker.contentItem.Window.window) picker.contentItem.Window.window.requestActivate()
                picker.forceActiveFocus()
            }
        }
    }

    function refresh() {
        desktop.cancelPreviews()
        if (kind === "window") {
            choice = -1
            windows = sessionCall.listShareWindows()
        }
        revision++
        grid.positionViewAtBeginning()
    }
    onAboutToShow: {
        mode = publishing ? 0 : sessionCall.shareMode
        withSound = live && sessionCall.shareAudio
        excludeApp = !publishing && sessionCall.canExcludeCallAudio && sessionCall.excludesCallAudio
        if (!live) {
            desktop.resetSelection()
            displayIndex = -1
            kind = "window"
            refresh()
        }
    }
    onAboutToHide: {
        desktop.cancelPreviews()
        desktop.cancelSelection()
    }
    onClosed: { windows = []; choice = -1 }
    onLiveChanged: if (visible && !live) close()

    contentItem: ColumnLayout {
        spacing: picker.compact ? 6 : picker.theme.gap
        RowLayout {
            Layout.fillWidth: true
            spacing: picker.compact ? 6 : picker.theme.gap
            Glyph { name: "screen"; size: 23; color: picker.theme.accent }
            Label {
                Layout.fillWidth: true
                text: picker.live ? qsTr("Sharing settings") : qsTr("Choose what to share")
                font.pixelSize: 19
                font.weight: Font.DemiBold
            }
            ActionButton {
                visible: !picker.live
                implicitHeight: 34
                kind: "quiet"
                hint: qsTr("Refresh previews")
                glyph: "refresh"
                onClicked: picker.refresh()
            }
        }
        Label {
            visible: picker.live
            Layout.fillWidth: true
            text: picker.publishing ? "" : picker.sessionCall.shareTarget
            elide: Text.ElideMiddle
            textFormat: Text.PlainText
            color: picker.theme.textMuted
        }
        RowLayout {
            visible: !picker.live
            Layout.fillWidth: true
            spacing: 5
            Repeater {
                model: [
                    {key:"area", label:qsTr("Area"), icon:"expand", id:"shareArea"},
                    {key:"window", label:qsTr("Window"), icon:"panel", id:"shareWindow"},
                    {key:"display", label:qsTr("Display"), icon:"screen", id:"shareDisplay"},
                    {key:"all", label:qsTr("All displays"), icon:"displays", id:"shareDesktop"}
                ]
                delegate: ActionButton {
                    required property var modelData
                    objectName: modelData.id
                    Layout.fillWidth: true
                    Layout.preferredWidth: modelData.key === "all" ? 1.22 : 1
                    glyph: picker.width > 560 ? modelData.icon : ""
                    text: modelData.label
                    kind: picker.kind === modelData.key ? "selected" : "secondary"
                    Accessible.checked: picker.kind === modelData.key
                    onClicked: picker.kind = modelData.key
                }
            }
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 92
            visible: !picker.live
            GridView {
                id: grid
                readonly property bool apps: picker.kind === "window"
                readonly property int columns: apps ? (width >= 600 ? 3 : 2) : Math.max(1,Math.min(2,count))
                objectName: apps ? "shareWindows" : "displayList"
                anchors.fill: parent
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                visible: apps || picker.kind === "display"
                cacheBuffer: 0
                cellWidth: Math.floor((width-7)/columns)
                cellHeight: apps ? Math.max(114,Math.floor(height/2)) : Math.max(112,Math.floor(height/Math.min(2,Math.max(1,Math.ceil(count/columns)))))
                model: !visible || !picker.showing ? null : apps ? picker.windows : picker.desktop.displays
                ScrollBar.vertical: ChatScrollBar {}
                delegate: Item {
                    id: entry
                    required property int index
                    required property var modelData
                    readonly property bool app: typeof modelData === "string"
                    readonly property string title: app ? modelData : modelData.label + "   ·   " + modelData.rect.width + " × " + modelData.rect.height
                    readonly property bool selected: app ? picker.choice === index+1 : picker.displayIndex === index
                    width: grid.cellWidth
                    height: grid.cellHeight
                    Button {
                        id: tile
                        anchors.fill: parent
                        anchors.margins: 4
                        objectName: (entry.app ? "shareApp-" : "shareMonitor-") + entry.index
                        padding: 0
                        Accessible.name: entry.title
                        Accessible.checked: entry.selected
                        onClicked: {
                            if (entry.app) picker.choice = entry.index+1
                            else picker.displayIndex = entry.index
                        }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                        ToolTip.visible: hovered && label.truncated
                        ToolTip.text: entry.title
                        ToolTip.delay: 450
                        background: Rectangle {
                            radius: 11
                            color: entry.selected ? picker.theme.accentSoft : tile.hovered ? picker.theme.surfaceHover : picker.theme.surfaceAlt
                            border.width: entry.selected || tile.visualFocus ? 2 : 1
                            border.color: entry.selected || tile.visualFocus ? picker.theme.accent : tile.hovered ? picker.theme.textDim : picker.theme.border
                            Behavior on color { ColorAnimation { duration: 110 } }
                        }
                        contentItem: Item {
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: 5
                                anchors.bottomMargin: 32
                                radius: 7
                                color: "#10131a"
                                Loader {
                                    id: thumbnail
                                    anchors.fill: parent
                                    anchors.margins: 3
                                    active: entry.visible && entry.y < grid.contentY+grid.height && entry.y+entry.height>grid.contentY && picker.showing
                                    sourceComponent: WindowSharePreview {
                                        objectName: (entry.app ? "appThumb-" : "displayThumb-") + entry.index
                                        desktop: picker.desktop
                                        targetWindow: picker.sessionCall.shareWindowAt(entry.app ? entry.index+1 : -1)
                                        displayIndex: entry.app ? -2 : entry.index
                                    }
                                    Connections {
                                        target: picker
                                        function onRevisionChanged() { if (thumbnail.item) { thumbnail.item.requested=false; thumbnail.item.request() } }
                                    }
                                }
                            }
                            RowLayout {
                                anchors.left: parent.left; anchors.right: parent.right
                                anchors.leftMargin: 10; anchors.rightMargin: 10
                                anchors.bottom: parent.bottom; height: 32
                                spacing: 7
                                Glyph { name: entry.app ? "panel" : "screen"; size: 16; color: entry.selected ? picker.theme.accent : picker.theme.textMuted }
                                Label {
                                    id: label
                                    text: entry.title
                                    textFormat: Text.PlainText
                                    font.pixelSize: 13
                                    font.weight: Font.Medium
                                    color: entry.selected ? picker.theme.accent : picker.theme.text
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                }
                                Glyph { visible: entry.selected; name: "check"; size: 16; color: picker.theme.accent }
                            }
                        }
                    }
                }
                Label {
                    anchors.centerIn: parent
                    width: parent.width - 16
                    visible: !grid.count
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    color: picker.theme.textMuted
                    text: grid.apps ? qsTr("No windows available. Open or restore a window and refresh.") : qsTr("No displays available")
                }
            }
            RowLayout {
                visible: picker.kind === "area" || picker.kind === "all"
                anchors.fill: parent
                spacing: 16
                Rectangle {
                    id: diagram
                    Layout.fillHeight: true
                    Layout.fillWidth: true
                    color: "#10131a"
                    radius: 10
                    border.color: picker.theme.border
                    readonly property rect bounds: picker.desktop.bounds
                    readonly property real ratio: Math.max(0,Math.min((width-12)/Math.max(1,bounds.width),(height-12)/Math.max(1,bounds.height)))
                    Loader {
                        id: allThumb
                        active: visible && picker.showing
                        anchors.fill: parent
                        anchors.margins: 6
                        sourceComponent: WindowSharePreview {
                            objectName: "desktopThumb"
                            desktop: picker.desktop
                            displayIndex: -1
                        }
                        Connections {
                            target: picker
                            function onRevisionChanged() { if (allThumb.item) { allThumb.item.requested=false; allThumb.item.request() } }
                        }
                    }
                    Rectangle {
                        objectName: "areaMap"
                        visible: picker.kind === "area" && picker.hasArea
                        x: (diagram.width-diagram.bounds.width*diagram.ratio)/2 + (picker.desktop.area.x-diagram.bounds.x)*diagram.ratio
                        y: (diagram.height-diagram.bounds.height*diagram.ratio)/2 + (picker.desktop.area.y-diagram.bounds.y)*diagram.ratio
                        width: Math.max(3,picker.desktop.area.width*diagram.ratio)
                        height: Math.max(3,picker.desktop.area.height*diagram.ratio)
                        color: "#4028ddaa"
                        border.color: "#28ddaa"
                        border.width: 2
                        radius: 3
                    }
                }
                ColumnLayout {
                    Layout.preferredWidth: picker.width*0.34
                    Layout.maximumWidth: picker.width*0.34
                    spacing: 8
                    Label {
                        Layout.fillWidth: true
                        font.weight: Font.DemiBold
                        text: picker.kind === "area" ? (picker.hasArea
                            ? qsTr("Area  ·  %1 × %2").arg(picker.desktop.area.width).arg(picker.desktop.area.height)
                            : qsTr("Choose an area"))
                            : qsTr("All displays  ·  %1 × %2").arg(diagram.bounds.width).arg(diagram.bounds.height)
                        wrapMode: Text.Wrap
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: !picker.compact || picker.kind === "all"
                        wrapMode: Text.Wrap
                        font.pixelSize: 13
                        color: picker.theme.textMuted
                        text: picker.kind === "area"
                            ? (picker.hasArea ? qsTr("A green outline marks the area while sharing.")
                                              : qsTr("Drag to select a rectangle. Press Esc to cancel."))
                            : qsTr("Everything on all screens will be visible, including notifications.")
                    }
                    ActionButton {
                        objectName: "drawShareArea"
                        visible: picker.kind === "area"
                        enabled: picker.desktop.displays.length > 0
                        text: picker.hasArea ? qsTr("Draw again") : qsTr("Draw area")
                        glyph: "expand"
                        onClicked: picker.desktop.beginSelection()
                    }
                }
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: picker.theme.border }
        RowLayout {
            Layout.fillWidth: true
            Label { text: qsTr("Sharing priority"); font.weight: Font.DemiBold; Layout.fillWidth: true }
            Toggle {
                id: sound
                objectName: "shareSound"
                enabled: Qt.platform.os === "windows" && (picker.publishing || !picker.sessionCall.outputAsInput)
                text: qsTr("Share computer sound")
                checked: picker.withSound && enabled
                onToggled: picker.withSound = checked
            }
        }
        Toggle {
            id:omitCall
            visible:!picker.publishing && picker.withSound && sound.enabled && picker.sessionCall.canExcludeCallAudio
            text:qsTr("Exclude QtMeet audio to prevent echo")
            checked:picker.excludeApp
            onToggled:picker.excludeApp=checked
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Slider {
                id: priority
                objectName: "prioritySlider"
                Layout.fillWidth: true
                Layout.leftMargin: 34; Layout.rightMargin: 34
                implicitHeight: 32
                padding: 0
                from: 0; to: 2; stepSize: 1; snapMode: Slider.SnapAlways
                value: picker.order.indexOf(picker.mode)
                onMoved: picker.mode = picker.order[Math.round(value)]
                Accessible.name: qsTr("Sharing priority")
                Accessible.description: picker.modes[picker.mode]
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                background: Rectangle {
                    y: (priority.height-height)/2
                    width: priority.width
                    height: 20
                    radius: 10
                    color: picker.theme.dark ? "#394156" : "#d3daea"
                    Rectangle {
                        height: parent.height
                        radius: height/2
                        width: priority.handle.x+priority.handle.width/2+10
                        color: "#2088ef"
                    }
                    Repeater {
                        model: 3
                        delegate: Rectangle {
                            required property int index
                            anchors.verticalCenter: parent.verticalCenter
                            x: 12+(priority.width-24)*index/2-width/2
                            width: 5; height: 5; radius: 3
                            color: index<priority.value ? "#a6d6ff" : picker.theme.textDim
                        }
                    }
                }
                handle: Rectangle {
                    x: priority.visualPosition*(priority.width-width)
                    y: (priority.height-height)/2
                    implicitWidth: 24; implicitHeight: 24; radius: 12
                    color: "white"
                    border.width: priority.visualFocus ? 2 : 1
                    border.color: priority.visualFocus ? "#198bff" : "#27000000"
                    scale: priority.pressed ? 1.12 : 1
                    Behavior on scale { NumberAnimation { duration: 100 } }
                }
            }
            Item {
                Layout.fillWidth: true
                implicitHeight: 22
                Repeater {
                    model: picker.order
                    delegate: Button {
                        required property int index
                        required property int modelData
                        objectName: "shareMode-" + modelData
                        x: 46+(parent.width-92)*index/2-width/2
                        width: 92; height: 23; padding: 0
                        text: picker.modes[modelData]
                        onClicked: picker.mode=modelData
                        background: Rectangle { radius: 7; color: parent.hovered || parent.visualFocus ? picker.theme.surfaceHover : "transparent" }
                        contentItem: Label {
                            text: parent.text
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            font.weight: Font.DemiBold; font.pixelSize: 13
                            color: picker.mode===parent.modelData ? picker.theme.accent : picker.theme.textMuted
                        }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                Layout.topMargin: 3
                wrapMode: Text.Wrap
                color: picker.theme.textMuted
                font.pixelSize: 12
                horizontalAlignment: Text.AlignHCenter
                text: !sound.enabled ? (!picker.publishing && picker.sessionCall.outputAsInput ? qsTr("Computer sound is selected as the microphone input.") : qsTr("Computer sound requires Windows."))
                    : !picker.withSound ? picker.descriptions[picker.mode]
                    : picker.publishing ? qsTr("Share the audio playing on the system default speaker.")
                    : picker.excludeApp ? qsTr("Shares other apps only. QtMeet videos and live channels are excluded.")
                    : qsTr("Shares the default speaker, including QtMeet. Mute the call speaker if you hear echo.")
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            ActionButton { objectName: "cancelSharing"; text: qsTr("Cancel"); kind: "quiet"; onClicked: picker.close() }
            ActionButton {
                objectName: "confirmSharing"
                text: picker.publishing ? qsTr("Publish screen") : picker.live ? qsTr("Apply") : qsTr("Start sharing")
                kind: "primary"
                enabled: !picker.drawing && (picker.live || picker.valid)
                onClicked: {
                    const audio = picker.withSound && sound.enabled
                    const start = !picker.live
                    const source = picker.choice
                    const type = picker.kind
                    const display = picker.displayIndex
                    picker.close()
                    if (picker.publishing) {
                        picker.publishRequested(type,type==="window"?source:display,picker.mode,audio)
                        return
                    }
                    picker.sessionCall.shareMode = picker.mode
                    if (start) {
                        if (type === "window") picker.sessionCall.startSharing(source)
                        else picker.sessionCall.startDesktopSharing(type,display)
                    }
                    if (audio) picker.sessionCall.excludesCallAudio=picker.excludeApp
                    picker.sessionCall.shareAudio = audio
                }
            }
        }
    }
}
