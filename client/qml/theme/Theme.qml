import QtQuick
import QtMeet

QtObject {
    readonly property bool admin: Qt.application.name === "QtMeetServer" || Qt.application.name.startsWith("Admin")
    readonly property bool dark: Shell.darkMode
    readonly property color rail: dark ? "#141623" : "#f7f7fe"
    readonly property color chatBg: dark ? "#0e1621" : "#e7eef5"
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
    readonly property color bubbleIn: dark ? "#182533" : "#ffffff"
    readonly property color bubbleOut: dark ? "#2b5278" : "#dcecff"
    readonly property int gapXs: 4
    readonly property int gapSm: 8
    readonly property int gap: 12
    readonly property int gapLg: 16
    readonly property int inset: 24
    readonly property int bubbleRadius: 16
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
    function presenceText(status,stamp) {
        if (stamp < 0) return qsTr("A long time ago")
        if (status === 1) return qsTr("Online")
        if (!stamp) return qsTr("Offline")
        const minutes = Math.floor((Date.now() - stamp)/60000)
        const days = Math.floor(minutes/1440)
        let when = qsTr("just now")
        if (days >= 365) when = days < 730 ? qsTr("1 year ago") : qsTr("%1 years ago").arg(Math.floor(days/365))
        else if (days >= 30) when = days < 60 ? qsTr("1 month ago") : qsTr("%1 months ago").arg(Math.floor(days/30))
        else if (days >= 7) when = days < 14 ? qsTr("1 week ago") : qsTr("%1 weeks ago").arg(Math.floor(days/7))
        else if (days >= 1) when = days === 1 ? qsTr("1 day ago") : qsTr("%1 days ago").arg(days)
        else if (minutes >= 60) when = minutes < 120 ? qsTr("1 hour ago") : qsTr("%1 hours ago").arg(Math.floor(minutes/60))
        else if (minutes >= 1) when = qsTr("%1 min ago").arg(minutes)
        return qsTr("Offline · %1").arg(when)
    }
}
