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
