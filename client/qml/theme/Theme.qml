import QtQuick
import QtMeet

QtObject {
    readonly property bool dark: Shell.darkMode
    readonly property color rail: dark ? "#141623" : "#f7f8fc"
    readonly property color chatBg: dark ? "#14192b" : "#d7e9d3"
    readonly property color bg: dark ? "#10121d" : "#f1f3fa"
    readonly property color surface: dark ? "#181b2a" : "#ffffff"
    readonly property color surfaceAlt: dark ? "#202436" : "#e9edf6"
    readonly property color surfaceHover: dark ? "#2a3046" : "#dce3f1"
    readonly property color border: dark ? "#33394f" : "#d0d8e6"
    readonly property color accent: dark ? "#afa5ff" : "#5540c0"
    readonly property color primary: "#6954db"
    readonly property color accentSoft: dark ? "#332e58" : "#e7e5ff"
    readonly property color text: dark ? "#f6f6ff" : "#17243a"
    readonly property color textMuted: dark ? "#b5bbd3" : "#495a75"
    readonly property color textDim: dark ? "#939bb9" : "#5c6c87"
    readonly property color success: dark ? "#52dbac" : "#087453"
    readonly property color successSoft: dark ? "#153931" : "#d6f4e8"
    readonly property color danger: dark ? "#ff939f" : "#b02540"
    readonly property color dangerSoft: dark ? "#482533" : "#fce4eb"
    readonly property color stop: "#96364c"
    readonly property color bubbleIn: dark ? surfaceAlt : "#ffffff"
    readonly property color bubbleOut: dark ? "#5746b9" : "#e8ffdc"
    readonly property int gapXs: 4
    readonly property int gapSm: 8
    readonly property int gap: 12
    readonly property int gapLg: 16
    readonly property int inset: 24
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
