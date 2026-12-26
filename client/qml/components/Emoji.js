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
    // Keep the full catalog for existing history. Only the picker is filtered.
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
function copySelection(event,editor,shell,rendered) {
    if ((!event.matches(Quick.StandardKey.Copy) && !event.matches(Quick.StandardKey.Cut)) || !editor.selectedText) return false
    let selection = editor.selectedText
    if (rendered && rendered.tokens.length) {
        // Inline images take one object-replacement character in a QTextDocument.
        let index = editor.getText(0,editor.selectionStart).split("\ufffc").length - 1
        selection = selection.replace(/\ufffc/g, () => rendered.tokens[index++] || "\ufffc")
    }
    shell.copyText(portable(selection))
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
    if (!symbol) return ""
    if (symbols.has(symbol)) return symbols.get(symbol)
    if (!symbol.startsWith(":")) return ""
    const entry=(catalog||[]).find(e => ":"+e.pattern+":" === symbol.toLowerCase())
    if (!entry) return ""
    if (entry.glyph) return symbols.get(entry.glyph) || ""
    return /^data:image\/png;base64,[a-zA-Z0-9+/=]+$/.test(entry.picture) ? entry.picture : ""
}

// Longest match keeps families, professions, modifiers and keycaps together.
function tokenAt(body,i,catalog) {
    if (firstUnits.has(body[i])) {
        for (let end=Math.min(i+longest,body.length);end>i;--end) {
            const glyph=body.slice(i,end)
            if (symbols.has(glyph)) return glyph
        }
    } else if (body[i]===":" && catalog?.length) {
        const match=/^:[a-z0-9_+-]{1,32}:/i.exec(body.slice(i,i+34))
        if (match && source(match[0],catalog)) return match[0]
    }
    return ""
}

function onlyEmoji(text,catalog) {
    const body=text.trim()
    if (!body) return false
    for (let i=0;i<body.length;) {
        if (/\s/.test(body[i])) { ++i; continue }
        const token=tokenAt(body,i,catalog)
        if (!token) return false
        i+=token.length
    }
    return true
}

function escapeText(text) {
    return text.replace(/&/g,"&amp;").replace(/</g,"&lt;").replace(/>/g,"&gt;").replace(/\n/g,"<br/>")
}

// The model and composer always contain text. Only display delegates use this
// markup, with image URLs from the local catalog or a validated custom PNG.
function inlineMessage(body,catalog,pixels,scale) {
    if (!body) return null
    let start=0, html=""
    const tokens=[]
    for (let i=0;i<body.length;) {
        const token=tokenAt(body,i,catalog)
        if (!token) { ++i; continue }
        html+=escapeText(body.slice(start,i))
        let url=source(token,catalog)
        if (scale && url.startsWith("image://emoji/")) url+="/"+Math.round(pixels*scale)
        html+='<img src="'+url+'" width="'+pixels+'" height="'+pixels+'" align="middle" />'
        tokens.push(token)
        i+=token.length
        start=i
    }
    if (!tokens.length) return null
    return {html:html+escapeText(body.slice(start)), tokens:tokens}
}

// Only generate internal links in text runs, never inside an image URL or markup.
function mentionLinks(html,dark) {
    if (!html.includes("@")) return html
    const color=dark ? "#8ed5ff" : "#00599d"
    return html.split(/(<[^>]*>)/g).map((part,i)=>i%2 ? part :
        part.replace(/(^|[^\w.])@([A-Za-z0-9_][A-Za-z0-9_-]{0,63})(?![\w-])/g,
            '$1<a href="mention:$2" style="color:'+color+';text-decoration:underline">@'+'$2</a>')).join("")
}
