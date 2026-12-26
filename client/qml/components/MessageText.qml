import QtQuick
import QtMeet
import "Emoji.js" as Emoji

TextEdit {
    id:body
    required property var theme
    required property string raw
    required property var catalog
    required property bool deleted
    property string markedBody
    property string emojiObjectName
    property bool allowLinks:true
    signal mention(string handle)
    readonly property string emojiImage:!deleted && raw.length<=128 ? Emoji.source(raw.trim(),catalog) : ""
    readonly property bool singleEmoji:!!emojiImage
    readonly property var inlineBody:singleEmoji || markedBody || !visible ? null : Emoji.inlineMessage(raw,catalog,20,Screen.devicePixelRatio)
    readonly property string formatted:markedBody || inlineBody?.html || ""
    readonly property real lastRight:lineCount<1 || width<=0 ? 0 : lineCount===1 ? implicitWidth : positionToRectangle(length).x
    width:singleEmoji ? 72 : parent.width
    height:singleEmoji ? 74 : implicitHeight
    anchors.horizontalCenter:parent.horizontalCenter
    font.family:Qt.platform.os==="windows" ? "Segoe UI" : Qt.application.font.family
    font.italic:deleted
    font.pixelSize:singleEmoji ? 64 : 14
    color:singleEmoji ? "transparent" : theme.text
    selectByMouse:true
    readOnly:true
    wrapMode:TextEdit.Wrap
    // Reused rows always keep the same document format, including pending messages.
    textFormat:TextEdit.RichText
    text:singleEmoji || !raw ? "" : '<span style="white-space:pre-wrap">'+Emoji.mentionLinks(formatted || Emoji.escapeText(raw),theme.dark)+'</span>'
    Keys.onPressed:event=>Emoji.copySelection(event,body,Shell,inlineBody)
    HoverHandler { enabled:body.allowLinks && !!body.hoveredLink; cursorShape:Qt.PointingHandCursor }
    TapHandler {
        enabled:body.allowLinks && !body.deleted && body.raw.includes("@")
        onTapped:point=>{
            if (point.modifiers & Qt.ControlModifier) return
            const link=body.linkAt(point.position.x,point.position.y)
            if (link.startsWith("mention:")) body.mention(link.slice(8))
        }
    }
    Image {
        anchors.centerIn:parent
        objectName:body.singleEmoji ? body.emojiObjectName : ""
        width:68; height:68; smooth:true; mipmap:true
        source:body.emojiImage
    }
}
