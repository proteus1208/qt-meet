import QtQuick
import "../theme"

// In-scene shadows also render with Qt Quick's software backend.
Rectangle {
    id: surface
    readonly property Theme paletteTheme: Theme {}
    radius: paletteTheme.radius
    color: paletteTheme.surface
    border.color: paletteTheme.border
    Repeater {
        model: surface.visible ? 12 : 0
        delegate: Rectangle {
            required property int index
            z: -1
            x: -index-1
            y: 3-index*0.67
            width: surface.width+2*(index+1)
            height: surface.height+2*(index+1)
            radius: surface.radius+index+1
            color: surface.paletteTheme.dark ? "#000008" : "#0c1f42"
            opacity: (surface.paletteTheme.dark ? 0.08 : 0.034) * (12-index)/12
        }
    }
}
