.pragma library
.import QtQuick 2.15 as Quick
.import "EmojiData.js" as Data

const groups = Array.from({ length: 9 }, () => [])
const symbols = new Map()
const names = new Map()
const entries = []
const codeByGlyph = new Map()
const glyphByCode = new Map()
const firstUnits = new Set()
const preferred = {"❤️":"heart","👍":"thumbsup","👎":"thumbsdown","😍":"heart_eyes",
    "😅":"sweat_smile","🥰":"smiling_face_with_three_hearts","😊":"blush","😢":"cry","😄":"smile",
    "😂":"joy","🚀":"rocket","😀":"grinning","👨‍💻":"man_technologist","👩‍💻":"woman_technologist"}
let longest = 0
for (const symbol of Object.keys(preferred)) glyphByCode.set(preferred[symbol],symbol)
// Reserve shorthand aliases before generating unique names for older variants.
glyphByCode.set("+1","👍")
glyphByCode.set("-1","👎")
for (const row of Data.rows) {
    const symbol=row[0], description=row[1]
    // Keep the full atlas for existing history. Only the picker is filtered.
    symbols.set(symbol,"image://emoji/"+row[2]+"-"+row[3])
    names.set(symbol,description)
    firstUnits.add(symbol[0])
    longest=Math.max(longest,symbol.length)
    const words=description.match(/[a-z0-9+-]+/g) || ["emoji"]
    let code=preferred[symbol] || words[0]
    if (/^\d+$/.test(code)) code="emoji_"+code
    for (let n=1;glyphByCode.has(code) && glyphByCode.get(code)!==symbol;++n) {
        if (n>=words.length || code.length>38) { code="emoji_"+row[2]+"_"+row[3]; break }
        code+="_"+words[n]
    }
    codeByGlyph.set(symbol,":"+code+":")
    glyphByCode.set(code,symbol)
    if (!selectable(symbol)) continue
    const entry=symbol+" "+description
    groups[row[4]].push(entry)
    entries.push(entry)
}

function selectable(symbol) {
    return symbol!=="🎌" && !/\ud83c[\udffb-\udfff]/.test(symbol) &&
           !/^\ud83c[\udde6-\uddff]/.test(symbol) && !symbol.includes("\udb40")
}
function portable(text) {
    // Longest match preserves keycaps, variation selectors and ZWJ sequences.
    let result=""
    for (let i=0;i<text.length;) {
        let end=i
        if (firstUnits.has(text[i])) {
            for (end=Math.min(i+longest,text.length);end>i;--end) {
                const token=codeByGlyph.get(text.slice(i,end))
                if (token) { result+=token; break }
            }
        }
        if (end===i) result+=text[i++]
        else i=end
    }
    return result
}
function expand(text,catalog) {
    if (!text || !text.includes(":")) return text
    return text.replace(/:([a-z0-9_+-]{1,72}):/gi,(token,key) => {
        const custom=(catalog||[]).find(e=>e.pattern===key.toLowerCase())
        return custom ? custom.glyph || token : glyphByCode.get(key.toLowerCase()) || token
    })
}
function copySelection(event,editor,shell) {
    if ((!event.matches(Quick.StandardKey.Copy) && !event.matches(Quick.StandardKey.Cut)) || !editor.selectedText) return false
    shell.copyText(portable(editor.selectedText))
    if (!editor.readOnly && event.matches(Quick.StandardKey.Cut)) editor.remove(editor.selectionStart,editor.selectionEnd)
    event.accepted=true
    return true
}
function pasteCodes(event,editor,shell,catalog) {
    if (!event.matches(Quick.StandardKey.Paste)) return false
    const raw=shell.clipboardText()
    const text=expand(raw,catalog)
    if (text===raw) return false
    const start=editor.selectionStart
    editor.remove(start,editor.selectionEnd)
    editor.insert(start,text)
    editor.cursorPosition=start+text.length
    event.accepted=true
    return true
}

function search(query) {
    const words = query.toLowerCase().replace(/[_-]/g, " ").split(/\s+/)
    return entries.filter(entry => words.every(word => entry.includes(word)))
}

function customEntries(catalog,query) {
    const term=query.toLowerCase().replace(/^:/,"")
    return (catalog || []).filter(e => (!e.glyph || selectable(e.glyph)) && e.pattern.includes(term))
        .map(e => (e.glyph || ":"+e.pattern+":")+" :"+e.pattern+":")
}
function source(symbol,catalog) {
    if (symbols.has(symbol)) return symbols.get(symbol)
    if (!symbol || !symbol.startsWith(":")) return ""
    return (catalog||[]).find(e => ":"+e.pattern+":" === symbol)?.picture || ""
}
// Never treat chat text as markup. The only image sources permitted are
// thumbnails produced by the server's custom emoji importer.
function richMessage(body,catalog) {
    if (!body || !catalog?.length || !body.includes(":")) return ""
    const safe=body.replace(/&/g,"&amp;").replace(/</g,"&lt;").replace(/>/g,"&gt;")
    let changed=false
    const html=safe.replace(/:([a-z0-9_+-]{1,32}):/gi,(token,name) => {
        const e=catalog.find(x=>x.pattern===name.toLowerCase())
        if (!e) return token
        if (e.glyph && symbols.has(e.glyph)) { changed=true; return e.glyph }
        if (!/^data:image\/png;base64,[a-zA-Z0-9+/=]+$/.test(e.picture)) return token
        changed=true
        return '<img src="'+e.picture+'" width="23" height="23" />'
    })
    return changed ? html.replace(/\n/g,"<br/>") : ""
}
