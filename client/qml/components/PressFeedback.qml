import QtQuick
import QtQuick.Templates as T

// No painting surface is allocated for idle controls, including pooled list delegates.
Loader {
    id: effect
    readonly property T.AbstractButton control: parent
    required property color ink
    property real radius: 10
    property real originX
    property real originY
    property real progress: 0
    anchors.fill: parent
    z: 1
    active: sweep.running
    objectName: "pressRipple"
    opacity: 0.18 * Math.min(1, (1 - progress) * 1.6)

    Connections {
        target: effect.control
        function onPressed() {
            const button = effect.control
            const center = button.visualFocus || (!button.pressX && !button.pressY)
            effect.originX = center ? button.width / 2 : button.pressX
            effect.originY = center ? button.height / 2 : button.pressY
            sweep.restart()
        }
    }
    NumberAnimation {
        id: sweep
        target: effect
        property: "progress"
        from: 0
        to: 1
        duration: 400
    }
    onProgressChanged: if (item) item.requestPaint()
    sourceComponent: Canvas {
        onPaint: {
            const ctx = getContext("2d")
            const x = effect.originX, y = effect.originY
            const dx = Math.max(x, width - x), dy = Math.max(y, height - y)
            const spread = 1 - Math.pow(1 - effect.progress, 3)
            ctx.clearRect(0, 0, width, height)
            ctx.save()
            ctx.beginPath()
            ctx.roundedRect(0, 0, width, height, effect.radius, effect.radius)
            ctx.clip()
            ctx.beginPath()
            ctx.arc(x, y, Math.sqrt(dx * dx + dy * dy) * spread, 0, 2 * Math.PI)
            ctx.fillStyle = effect.ink
            ctx.fill()
            ctx.restore()
        }
    }
}
