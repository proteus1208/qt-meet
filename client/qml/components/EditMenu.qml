import QtQuick
import QtQuick.Controls

AppMenu {
    id:menu
    required property var editor
    property var pasteAction
    property var copyAction
    function copySelection(cut) {
        if (!copyAction) { if (cut) editor.cut(); else editor.copy(); return }
        copyAction(editor.selectedText)
        if (cut) editor.remove(editor.selectionStart,editor.selectionEnd)
    }
    readonly property bool protectedText:editor.echoMode!==undefined && editor.echoMode!==TextInput.Normal
    readonly property bool selected:editor.selectionStart!==editor.selectionEnd
    implicitWidth:201
    AppMenuItem { glyph:"undo"; text:qsTr("Undo"); enabled:menu.editor.canUndo; onTriggered:menu.editor.undo() }
    AppMenuItem { glyph:"redo"; text:qsTr("Redo"); enabled:menu.editor.canRedo; onTriggered:menu.editor.redo() }
    AppMenuItem { glyph:"cut"; text:qsTr("Cut"); enabled:menu.selected && !menu.protectedText && !menu.editor.readOnly; onTriggered:menu.copySelection(true) }
    AppMenuItem { glyph:"copy"; text:qsTr("Copy"); enabled:menu.selected && !menu.protectedText; onTriggered:menu.copySelection(false) }
    AppMenuItem {
        glyph:"paste"; text:qsTr("Paste")
        // Reading canPaste subscribes every hidden editor to clipboard changes.
        // Let the focused editor request data only on an explicit paste.
        enabled:!menu.editor.readOnly
        onTriggered:if(menu.pasteAction) menu.pasteAction(); else menu.editor.paste()
    }
    AppMenuItem {
        glyph:"trash"; text:qsTr("Delete"); destructive:true
        enabled:menu.selected && !menu.editor.readOnly
        onTriggered:menu.editor.remove(menu.editor.selectionStart,menu.editor.selectionEnd)
    }
    AppMenuItem { glyph:"check"; text:qsTr("Select all"); enabled:menu.editor.length>0; onTriggered:menu.editor.selectAll() }
}
