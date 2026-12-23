import QtQuick

QtObject {
    readonly property color bg: "#10121d"
    readonly property color surface: "#181b2a"
    readonly property color surfaceAlt: "#202436"
    readonly property color surfaceHover: "#2a3046"
    readonly property color border: "#33394f"
    readonly property color accent: "#afa5ff"
    readonly property color primary: "#6954db"
    readonly property color accentSoft: "#332e58"
    readonly property color text: "#f6f6ff"
    readonly property color textMuted: "#b5bbd3"
    readonly property color textDim: "#939bb9"
    readonly property color success: "#52dbac"
    readonly property color successSoft: "#153931"
    readonly property color danger: "#ff939f"
    readonly property color dangerSoft: "#482533"
    readonly property color stop: "#96364c"
    readonly property color bubbleIn: surfaceAlt
    readonly property color bubbleOut: "#5746b9"
    readonly property int radius: 16
    readonly property int radiusSm: 10

    function formatBytes(value) {
        let n = Math.max(0, Number(value))
        const units = ["B", "KB", "MB", "GB", "TB"]
        let i = 0
        while (n >= 1024 && i < units.length - 1) {
            n /= 1024
            ++i
        }
        return n.toFixed(i ? 1 : 0) + " " + units[i]
    }
    function presenceText(status) {
        return [qsTr("Offline"), qsTr("Online"), qsTr("Busy"), qsTr("In a call")][status] || qsTr("Offline")
    }
}
