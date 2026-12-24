import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../theme"

Popup {
    id: picker
    objectName: "sharePicker"
    required property var sessionCall
    readonly property Theme theme: Theme {}
    readonly property var modes: [qsTr("Balanced"), qsTr("Quality"), qsTr("Responsive")]
    readonly property var descriptions: [
        qsTr("Balance text clarity and motion as the connection changes."),
        qsTr("Keep small text sharp. Motion may slow on busy connections."),
        qsTr("Keep scrolling and motion smooth. Fine detail may soften.")
    ]
    readonly property bool live: sessionCall.screenSharing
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
    property var windows: []
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    width: Math.min(live ? 506 : 636, parent.width - 24)
    height: Math.min(live ? 296 : 554, parent.height - 24)
    padding: 20
    opacity: drawing ? 0 : 1
    closePolicy: drawing ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: PanelSurface { color: picker.theme.surface; radius: picker.theme.radius; border.color: picker.theme.border }
    Overlay.modal: Rectangle { color: picker.drawing ? "transparent" : "#87070b17" }
    Connections {
        target: picker.desktop
        function onLayoutChanged() {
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
        choice = -1
        windows = sessionCall.listShareWindows()
        windowList.positionViewAtBeginning()
    }
    onAboutToShow: {
        mode = sessionCall.shareMode
        if (!live) {
            desktop.resetSelection()
            displayIndex = -1
            kind = "window"
            refresh()
        }
    }
    onAboutToHide: {
        if (preview.item) preview.item.stopPreview()
        desktop.cancelSelection()
    }
    onClosed: { windows = []; choice = -1 }
    onLiveChanged: if (visible && !live) close()

    contentItem: ColumnLayout {
        spacing: picker.theme.gap
        RowLayout {
            Layout.fillWidth: true
            spacing: picker.theme.gap
            Glyph { name: "screen"; size: 23; color: picker.theme.accent }
            Label {
                Layout.fillWidth: true
                text: picker.live ? qsTr("Sharing settings") : qsTr("Choose what to share")
                font.pixelSize: 19
                font.weight: Font.DemiBold
            }
            ActionButton {
                visible: !picker.live && picker.kind === "window"
                implicitHeight: 34
                kind: "quiet"
                hint: qsTr("Refresh windows")
                glyph: "refresh"
                onClicked: picker.refresh()
            }
        }
        Label {
            visible: picker.live
            Layout.fillWidth: true
            text: picker.sessionCall.shareTarget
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
        Rectangle {
            visible: !picker.live && picker.kind === "window"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 56
            color: picker.theme.bg
            radius: picker.theme.radiusSm
            border.color: picker.theme.border
            ListView {
                id: windowList
                objectName: "shareWindows"
                anchors.fill: parent
                anchors.margins: 5
                anchors.rightMargin: previewBox.visible ? previewBox.width + 10 : 5
                spacing: 2
                clip: true
                model: picker.windows
                ScrollBar.vertical: ScrollBar {}
                delegate: ActionButton {
                    required property int index
                    required property string modelData
                    width: windowList.width - 10
                    implicitHeight: 38
                    alignLeft: true
                    text: modelData
                    hint: modelData
                    glyph: picker.choice === index + 1 ? "check" : "panel"
                    kind: picker.choice === index + 1 ? "selected" : "quiet"
                    onClicked: picker.choice = index + 1
                }
            }
            Rectangle {
                id: previewBox
                visible: preview.active
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.margins: 5
                width: Math.round(parent.width * 0.41)
                radius: 7
                color: "#0a0c13"
                Loader {
                    id: preview
                    active: picker.visible && !picker.live && picker.kind === "window" && picker.choice > 0
                    anchors.fill: parent
                    anchors.margins: 4
                    sourceComponent: WindowSharePreview {
                        targetWindow: picker.sessionCall.shareWindowAt(picker.choice)
                    }
                }
            }
            Label {
                visible: !windowList.count
                anchors.centerIn: parent
                width: parent.width - 16
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: picker.theme.textMuted
                text: qsTr("No windows available. Open or restore a window and refresh.")
            }
        }
        Rectangle {
            visible: !picker.live && picker.kind !== "window"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 124
            color: picker.theme.bg
            radius: picker.theme.radiusSm
            border.color: picker.theme.border
            RowLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 16
                Item {
                    id: diagram
                    Layout.fillHeight: true
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    readonly property rect desktopBounds: picker.desktop.bounds
                    readonly property real ratio: Math.max(0, Math.min((width-8)/Math.max(1,desktopBounds.width),
                                                                     (height-8)/Math.max(1,desktopBounds.height)))
                    function px(x) { return (width-desktopBounds.width*ratio)/2 + (x-desktopBounds.x)*ratio }
                    function py(y) { return (height-desktopBounds.height*ratio)/2 + (y-desktopBounds.y)*ratio }
                    Repeater {
                        model: picker.desktop.displays
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            readonly property bool chosen: picker.kind === "all" || (picker.kind === "display" && picker.displayIndex === index)
                            x: diagram.px(modelData.rect.x)+2
                            y: diagram.py(modelData.rect.y)+2
                            width: Math.max(1,modelData.rect.width*diagram.ratio-4)
                            height: Math.max(1,modelData.rect.height*diagram.ratio-4)
                            radius: 6
                            color: chosen ? picker.theme.accentSoft : picker.theme.surfaceAlt
                            border.color: chosen ? picker.theme.accent : picker.theme.textDim
                            border.width: 2
                            Label {
                                anchors.centerIn: parent
                                text: parent.index + 1
                                font.pixelSize: 22
                                font.weight: Font.DemiBold
                                color: parent.chosen ? picker.theme.accent : picker.theme.textMuted
                            }
                            MouseArea {
                                anchors.fill: parent
                                enabled: picker.kind === "display"
                                cursorShape: Qt.PointingHandCursor
                                onClicked: picker.displayIndex = parent.index
                            }
                        }
                    }
                    Rectangle {
                        objectName: "areaMap"
                        visible: picker.kind === "area" && picker.hasArea
                        x: diagram.px(picker.desktop.area.x)
                        y: diagram.py(picker.desktop.area.y)
                        width: Math.max(3,picker.desktop.area.width*diagram.ratio)
                        height: Math.max(3,picker.desktop.area.height*diagram.ratio)
                        color: "#4028ddaa"
                        border.color: picker.theme.success
                        border.width: 2
                        radius: 3
                    }
                }
                ListView {
                    objectName: "displayList"
                    visible: picker.kind === "display"
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1.15
                    Layout.fillHeight: true
                    model: picker.desktop.displays
                    spacing: 5
                    clip: true
                    ScrollBar.vertical: ScrollBar {}
                    delegate: ActionButton {
                        required property int index
                        required property var modelData
                        objectName: "shareMonitor-" + index
                        width: ListView.view.width - 8
                        implicitHeight: 58
                        alignLeft: true
                        kind: picker.displayIndex === index ? "selected" : "secondary"
                        glyph: picker.displayIndex === index ? "check" : "screen"
                        text: modelData.label + "\n" + modelData.rect.width + " × " + modelData.rect.height
                        hint: modelData.model || modelData.name
                        onClicked: picker.displayIndex = index
                    }
                    Label {
                        visible: !parent.count
                        anchors.centerIn: parent
                        text: qsTr("No displays available")
                        color: picker.theme.textMuted
                    }
                }
                ColumnLayout {
                    visible: picker.kind === "area" || picker.kind === "all"
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1.15
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 8
                    Label {
                        Layout.fillWidth: true
                        font.weight: Font.DemiBold
                        color: picker.theme.text
                        wrapMode: Text.Wrap
                        text: picker.kind === "area" ? (picker.hasArea
                            ? qsTr("Area  ·  %1 × %2 px").arg(picker.desktop.area.width).arg(picker.desktop.area.height)
                            : qsTr("Select a rectangle"))
                            : qsTr("Entire desktop  ·  %1 × %2 px").arg(diagram.desktopBounds.width).arg(diagram.desktopBounds.height)
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: 13
                        color: picker.theme.textMuted
                        text: picker.kind === "area"
                            ? (picker.hasArea ? qsTr("The green outline stays visible while you share. You can click through it.")
                                              : qsTr("Drag across the screen, then release to review. Press Esc to cancel."))
                            : qsTr("Everything on all connected displays will be visible, including notifications.")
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
        Label { text: qsTr("Sharing priority"); font.weight: Font.DemiBold }
        RowLayout {
            spacing: picker.theme.gapXs
            Layout.fillWidth: true
            Repeater {
                model: picker.modes
                delegate: ActionButton {
                    required property int index
                    required property string modelData
                    objectName: "shareMode-" + index
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    implicitHeight: 38
                    text: modelData
                    kind: picker.mode === index ? "selected" : "secondary"
                    Accessible.checked: picker.mode === index
                    onClicked: picker.mode = index
                }
            }
        }
        Label {
            Layout.fillWidth: true
            Layout.minimumHeight: 36
            Layout.fillHeight: picker.live
            wrapMode: Text.Wrap
            color: picker.theme.textMuted
            font.pixelSize: 13
            text: picker.descriptions[picker.mode]
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            ActionButton { objectName: "cancelSharing"; text: qsTr("Cancel"); kind: "quiet"; onClicked: picker.close() }
            ActionButton {
                objectName: "confirmSharing"
                text: picker.live ? qsTr("Apply") : qsTr("Start sharing")
                kind: "primary"
                enabled: !picker.drawing && (picker.live || picker.valid)
                onClicked: {
                    const start = !picker.live
                    const source = picker.choice
                    const type = picker.kind
                    const display = picker.displayIndex
                    picker.close()
                    picker.sessionCall.shareMode = picker.mode
                    if (start) {
                        if (type === "window") picker.sessionCall.startSharing(source)
                        else picker.sessionCall.startDesktopSharing(type,display)
                    }
                }
            }
        }
    }
}
