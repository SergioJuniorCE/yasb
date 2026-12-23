.pragma library
// What Quick Launch's providers share. A result is { title, description, icon, char, query, run, menu, preview, path,
// separator, loading, pick }. run() is true to close the popup, false to search again and undefined to leave it.

function initials(target) {
    let out = ""
    for (let i = 0; i < target.length; i++) {
        const c = target[i], before = target[i - 1]
        const upper = x => x !== x.toLowerCase()
        if (!i || (upper(c) && !upper(before)) || (before === " " && c !== " ")) out += c.toLowerCase()
    }
    return out
}
// 6 for the very initials, 5 for their start, 4 the name's start, 3 a word's, 2 inside, 1 in order, and null for none
function fuzzy(query, target) {
    if (!query) return 0
    if (!target) return null
    const q = query.toLowerCase(), t = target.toLowerCase(), first = initials(target)
    if (first.startsWith(q)) return first === q ? 6 : 5
    if (t.startsWith(q)) return 4
    if (t.split(/\s+/).some(word => word.startsWith(q))) return 3
    if (t.includes(q)) return 2
    let at = 0
    for (const c of t) if (c === q[at]) at++
    return at >= q.length ? 1 : null
}
function grouped(text) {
    const [whole, rest] = text.split(".")
    return whole.replace(/\B(?=(\d{3})+(?!\d))/g, ",") + (rest === undefined ? "" : "." + rest)
}
function trimmed(text) { return text.includes(".") ? text.replace(/0+$/, "").replace(/\.$/, "") : text }
// Python's %g
function general(value, digits = 6) {
    if (!isFinite(value)) return isNaN(value) ? "nan" : value > 0 ? "inf" : "-inf"
    if (value === 0) return "0"
    const [mantissa, exponent] = value.toExponential(digits - 1).split("e")
    const e = Number(exponent)
    if (e < -4 || e >= digits) return trimmed(mantissa) + "e" + (e < 0 ? "-" : "+") + String(Math.abs(e)).padStart(2, "0")
    return trimmed(value.toFixed(digits - 1 - e))
}
const pad = (n, size = 2) => String(n).padStart(size, "0")
const DAYS = ["Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"]
const MONTHS = ["January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"]
// Python's strftime, for what people use of it
function time(format, d) {
    const hour = d.getHours() % 12 || 12
    const parts = { Y: d.getFullYear(), m: pad(d.getMonth() + 1), d: pad(d.getDate()), H: pad(d.getHours()), I: pad(hour), M: pad(d.getMinutes()),
        S: pad(d.getSeconds()), p: d.getHours() < 12 ? "AM" : "PM", A: DAYS[d.getDay()], a: DAYS[d.getDay()].slice(0, 3), B: MONTHS[d.getMonth()],
        b: MONTHS[d.getMonth()].slice(0, 3), y: pad(d.getFullYear() % 100), "%": "%" }
    return format.replace(/%([a-zA-Z%])/g, (all, key) => parts[key] ?? all)
}
// The same, for a date shown as it is in UTC
function utc(d) { return new Date(d.getTime() + d.getTimezoneOffset() * 60000) }
function size(bytes) {
    if (!(bytes > 0)) return ""
    let i = 0
    for (; bytes >= 1024 && i < 5; i++) bytes /= 1024
    return bytes.toFixed(i ? 1 : 0) + " " + ["B", "KB", "MB", "GB", "TB", "PB"][i]
}
function url(path) { return path ? "file:///" + path.replace(/\\/g, "/").split("/").map((part, i) => i ? encodeURIComponent(part) : part).join("/") : "" }
// Qt's engine has no matchAll. The pattern must be a global one.
function all(text, pattern) {
    const out = []
    for (let found; (found = pattern.exec(text));) out.push(found)
    return out
}
// Equals keep their order, which sort in Qt's engine doesn't
function sorted(list, compare) {
    return list.map((one, i) => ({ one, i })).sort((a, b) => compare(a.one, b.one) || a.i - b.i).map(pair => pair.one)
}
function parse(text) { try { return JSON.parse(text) } catch (e) { return null } }
function unescape(text) {
    const names = { amp: "&", lt: "<", gt: ">", quot: "\"", apos: "'" }
    return text.replace(/<!\[CDATA\[([\s\S]*?)\]\]>/g, "$1").replace(/&(#x?[\da-f]+|\w+);/gi, (all, name) => name[0] === "#"
        ? String.fromCodePoint(Number(name[1].toLowerCase() === "x" ? "0" + name.slice(1) : name.slice(1))) : names[name] ?? all)
}
// A tool and its argument, or the tools there are
function tools(list, icon, query, runs) {
    const tiles = all => all.map(key => ({ title: list[key][0], description: list[key][1], icon, query: key + " " }))
    if (!query) return tiles(Object.keys(list))
    const [, name, rest] = /^(\S+)\s*([\s\S]*)$/.exec(query)
    if (runs[name.toLowerCase()]) return runs[name.toLowerCase()](rest.trim())
    const q = query.toLowerCase()
    const some = Object.keys(list).filter(key => [key].concat(list[key]).some(text => text.toLowerCase().includes(q)))
    return tiles(some.length ? some : Object.keys(list))
}
function copied(host, icon) {
    return (title, description, text) => {
        if (text === undefined || text === "") return { title, description, icon }
        const run = () => { host.copy(String(text)); return true }
        return { title, description, icon, run, menu: [{ label: "Copy to clipboard", run }] }
    }
}
