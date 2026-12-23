.pragma library
// Places are kept as { key: { is_pinned, index } }, as in YASB 3.
const BATTERY = "7820ae75-23e3-4229-82c1-e41cb67d5b9c"
const VOLUME = "7820ae73-23e3-4229-82c1-e41cb67d5b9c"
const NETWORK = "7820ae74-23e3-4229-82c1-e41cb67d5b9c"

function screenId(screen) {
    if (!screen) return ""
    // Letters, digits and _, in any language. Qt's expressions have no classes for that
    return Array.from((screen.manufacturer + screen.name + screen.serialNumber).toUpperCase())
        .filter(c => /[0-9A-Z_]/.test(c) || c.toLowerCase() !== c || c > "\u2fff").join("")
}

// Puts a new icon where it was, or last among the unpinned
function place(icon, lists, places) {
    const end = Object.keys(places).length
    const indexOf = other => places[other.key]?.index ?? end
    const saved = places[icon.key] ?? places[icon.path]
    const list = saved?.is_pinned ? lists.pinned : lists.unpinned
    const index = saved?.index ?? end
    const at = list.findIndex(other => indexOf(other) > index)
    list.splice(at < 0 ? list.length : at, 0, icon)
}

// The places after a move. Icons that are not there now keep theirs
function saved(places, pinned, unpinned) {
    const out = Object.assign({}, places)
    const keys = { true: [...new Set(pinned)], false: [...new Set(unpinned)] }
    for (const side of [true, false]) {
        const old = Object.keys(out).filter(key => out[key].is_pinned === side && !keys[!side].includes(key))
            .sort((a, b) => out[a].index - out[b].index)
        const shown = keys[side].slice()
        const order = old.map(key => keys[side].includes(key) ? shown.shift() : key).concat(shown)
        // concat took what was left once map had finished
        order.forEach((key, index) => out[key] = { is_pinned: side, index })
    }
    return out
}
