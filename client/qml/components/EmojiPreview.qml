import QtQuick
import QtQuick.Controls
import "Emoji.js" as Emoji

Label {
    property string body: ""
    property var catalog: []
    property int emojiSize: 19
    readonly property string line: body.slice(0,512).replace(/\s+/g," ")
    readonly property var rendered: Emoji.inlineMessage(line,catalog,emojiSize)
    text: rendered ? rendered.html : Emoji.escapeText(line)
    textFormat: Text.StyledText
    Accessible.name: line
    verticalAlignment: Text.AlignVCenter
    maximumLineCount: 1
    elide: Text.ElideRight
    clip: true
}
