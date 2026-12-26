import QtQuick
import QtQuick.Controls
import QtMeet
import "../theme"
import "Emoji.js" as Emoji

TextArea {
    id:composer
    required property var suggestions
    readonly property Theme draftTheme:Theme {}
    textFormat:TextEdit.PlainText
    color:draftTheme.text
    placeholderTextColor:draftTheme.textDim
    selectionColor:draftTheme.primary
    selectedTextColor:"white"
    font.pixelSize:15
    wrapMode:TextEdit.Wrap
    verticalAlignment:TextEdit.AlignVCenter
    onCursorPositionChanged:if (suggestions) suggestions.update()
    onActiveFocusChanged:if (suggestions) suggestions.update()
    onTextChanged:{
        Qt.callLater(styleDraft)
        if (suggestions) suggestions.update()
    }
    // Keep the editor document as plain text for undo, IME, clipboard
    // and the wire format. Only the display layer draws local tiles.
    required property var catalog
    required property var stylist
    property var tiles:[]
    property color mentionColor:draftTheme.dark ? "#8ed5ff" : "#00599d"
    function styleDraft() {
        const ranges=[]
        const body=text
        for (let i=0;i<body.length;) {
            const symbol=Emoji.tokenAt(body,i,catalog)
            if (!symbol) { ++i; continue }
            ranges.push({start:i,end:i+symbol.length,url:Emoji.source(symbol,catalog)})
            i+=symbol.length
        }
        stylist.styleComposer(textDocument,ranges,mentionColor)
        tiles=ranges
    }
    Component.onCompleted:Qt.callLater(styleDraft)
    onCatalogChanged:Qt.callLater(styleDraft)
    onMentionColorChanged:Qt.callLater(styleDraft)
    onInputMethodComposingChanged:if (suggestions) suggestions.update()
    onSelectionStartChanged:if (suggestions) suggestions.update()
    onSelectionEndChanged:if (suggestions) suggestions.update()
    Repeater {
        model:composer.tiles
        delegate:Image {
            required property var modelData
            objectName:"composerEmoji-"+modelData.start
            readonly property rect box:{
                const layout=[composer.width,composer.contentHeight,composer.preeditText,composer.cursorPosition]
                // A delegate survives until the queued style pass after an edit.
                if (modelData.end>composer.length) return Qt.rect(0,0,0,0)
                const a=composer.positionToRectangle(modelData.start)
                const b=composer.positionToRectangle(modelData.end)
                const sameLine=Math.abs(b.y-a.y)<2
                const span=sameLine ? Math.abs(b.x-a.x) : 20
                return Qt.rect(sameLine?Math.min(a.x,b.x):a.x,a.y,span,a.height)
            }
            visible:box.height>0
            width:Math.max(1,Math.min(20,box.width,box.height))
            height:width
            x:box.x+(box.width-width)/2; y:box.y+(box.height-height)/2
            source:modelData.url
            sourceSize:Qt.size(40,40)
            smooth:true
        }
    }
}
