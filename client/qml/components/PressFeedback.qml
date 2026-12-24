import QtQuick
import QtQuick.Templates as T

// All overlapping waves share one temporary canvas. No surface or timer is
// needed while the control is idle.
Loader {
    id: effect
    readonly property T.AbstractButton control: parent
    required property color ink
    property real radius: 10
    property var waves: []
    readonly property int waveCount: waves.length
    anchors.fill: parent
    z: 1
    active: waveCount > 0
    objectName: "pressRipple"
    Connections {
        target: effect.control
        function onPressed() {
            const button = effect.control
            const center = button.visualFocus || (!button.pressX && !button.pressY)
            const x = center ? button.width / 2 : button.pressX
            const y = center ? button.height / 2 : button.pressY
            const dx = Math.max(x, button.width - x), dy = Math.max(y, button.height - y)
            effect.waves = effect.waves.slice(-15).concat([{x: x, y: y, size: Math.sqrt(dx*dx + dy*dy), age: 0}])
        }
    }
    sourceComponent: Canvas {
        id: surface
        FrameAnimation {
            running: true
            onTriggered: {
                const waves = effect.waves
                for (let wave of waves) wave.age += frameTime / 0.46
                if (waves.length && waves[0].age >= 1)
                    effect.waves = waves.filter(w => w.age < 1)
                if (effect.active) surface.requestPaint()
            }
        }
        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            ctx.save()
            ctx.beginPath()
            ctx.roundedRect(0, 0, width, height, effect.radius, effect.radius)
            ctx.clip()
            ctx.fillStyle = effect.ink
            for (const wave of effect.waves) {
                ctx.globalAlpha = 0.19 * Math.min(1, (1 - wave.age) * 1.6)
                ctx.beginPath()
                ctx.arc(wave.x, wave.y, wave.size * (1 - Math.pow(1 - wave.age, 3)), 0, 2 * Math.PI)
                ctx.fill()
            }
            ctx.restore()
        }
    }
}
