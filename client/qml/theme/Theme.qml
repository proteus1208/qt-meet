import QtQuick
import QtMeet

QtObject {
    readonly property bool admin: Qt.application.name === "QtMeetServer" || Qt.application.name.startsWith("Admin")
    readonly property bool dark: Shell.darkMode
    readonly property color rail: dark ? "#141623" : "#f7f7fe"
    readonly property color chatBg: dark ? "#14192b" : "#f1efff"
    readonly property color bg: dark ? (admin ? "#051024" : "#10121d") : "#f1f3fa"
    readonly property color surface: dark ? (admin ? "#0d1e35" : "#181b2a") : "#ffffff"
    readonly property color surfaceAlt: dark ? (admin ? "#142c47" : "#202436") : "#e9edf6"
    readonly property color surfaceHover: dark ? "#2a3046" : "#dce3f1"
    readonly property color border: dark ? (admin ? "#213e59" : "#33394f") : "#d0d8e6"
    readonly property color accent: admin ? (dark ? "#55e7f7" : "#06627c") : dark ? "#afa5ff" : "#5540c0"
    readonly property color primary: admin ? "#087798" : "#6246de"
    readonly property color accentSoft: admin ? (dark ? "#073c53" : "#d7f4fa") : dark ? "#332e58" : "#e8e5ff"
    readonly property color text: dark ? "#f6f6ff" : "#17243a"
    readonly property color textMuted: dark ? "#b5bbd3" : "#495a75"
    readonly property color textDim: dark ? "#939bb9" : "#5c6c87"
    readonly property color success: dark ? "#52dbac" : "#087453"
    readonly property color successSoft: dark ? "#153931" : "#d6f4e8"
    readonly property color danger: dark ? "#ff939f" : "#b02540"
    readonly property color dangerSoft: dark ? "#482533" : "#fce4eb"
    readonly property color stop: "#96364c"
    readonly property color bubbleIn: dark ? surfaceAlt : "#ffffff"
    readonly property color bubbleOut: dark ? "#5746b9" : "#e4deff"
    readonly property int gapXs: 4
    readonly property int gapSm: 8
    readonly property int gap: 12
    readonly property int gapLg: 16
    readonly property int inset: 24
    readonly property int bubbleRadius: 13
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
