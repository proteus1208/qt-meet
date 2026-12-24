.pragma library
.import "EmojiData.js" as Data

const groups = Array.from({ length: 9 }, () => [])
const symbols = new Map()
const entries = Data.rows.map(row => {
    const entry = row[0] + " " + row[1]
    groups[row[4]].push(entry)
    symbols.set(row[0], "image://emoji/" + row[2] + "-" + row[3])
    return entry
})

function search(query) {
    const words = query.toLowerCase().replace(/[_-]/g, " ").split(/\s+/)
    return entries.filter(entry => words.every(word => entry.includes(word)))
}

function customEntries(catalog,query) {
    const term=query.toLowerCase().replace(/^:/,"")
    return (catalog || []).filter(e => e.pattern.includes(term))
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
