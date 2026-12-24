import QtQuick

// Decode stills once and only run the animation on a visible GIF.
Loader {
    id: art
    required property string media
    property url sourceUrl
    property int resolution: 0
    property bool animate: false
    readonly property int imageStatus: item ? item.status : Image.Null
    active: visible && !!sourceUrl.toString()
    sourceComponent: media==="gif" ? animated : still
    Component {
        id: still
        Image {
            source:art.sourceUrl
            fillMode:Image.PreserveAspectFit
            asynchronous:true
            sourceSize.width:art.resolution || -1
        }
    }
    Component {
        id: animated
        AnimatedImage {
            source:art.sourceUrl
            asynchronous:true
            fillMode:Image.PreserveAspectFit
            playing:art.animate && visible
        }
    }
}
