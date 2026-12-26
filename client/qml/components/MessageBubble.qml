import QtQuick

Rectangle {
    id:bubble
    required property var theme
    required property bool outgoing
    required property bool first
    required property bool last
    required property bool visual
    required property bool singleEmoji
    property bool selected:false
    color:selected ? (theme.dark ? (outgoing ? "#3074a8" : "#244b6b") : "#b6dff9")
                   : singleEmoji ? "transparent" : outgoing ? theme.bubbleOut : theme.bubbleIn
    Behavior on color { ColorAnimation { duration:140 } }
    radius:theme.bubbleRadius
    topRightRadius:outgoing && !first && !visual ? 5 : radius
    topLeftRadius:!outgoing && !first && !visual ? 5 : radius
    bottomRightRadius:outgoing && !visual ? (last ? 0 : 5) : radius
    bottomLeftRadius:!outgoing && !visual ? (last ? 0 : 5) : radius
    MessageTail { visible:bubble.last && !bubble.visual && !bubble.singleEmoji; outgoing:bubble.outgoing; fill:bubble.color }
}
