.pragma library
.import "shared.js" as S
.import "lists.js" as Lists
.import "emoji.js" as Emoji
// Emoji, city times, developers' and network tools.

function emoji(host, config) {
    const icon = "emoji"
    const pins = () => host.kept("emoji_pins") ?? {}
    function row(char, name, description) {
        const pinned = char in pins(), copy = () => { host.copy(char); return true }
        return { title: name, description, char, run: copy, menu: [{ label: "Copy", run() { host.copy(char) } }, { label: pinned ? "Unpin emoji" : "Pin emoji", run() {
            const all = Object.assign({}, pins())
            if (pinned) delete all[char]
            else all[char] = name
            host.keep("emoji_pins", all)
            return false
        } }] }
    }
    return {
        name: "Emoji Search", placeholder: "Search emojis...", icon, match: () => false,
        results(query) {
            if (!query) return Object.keys(pins()).map(char => row(char, pins()[char], "Pinned emoji - press Enter to copy"))
                .concat({ title: "Emoji Search", description: "Type a name to search emojis - e.g. smile, heart, fire", icon })
            const q = query.toLowerCase(), kept = pins()
            const found = Emoji.ALL.filter(e => e.name.toLowerCase().includes(q) || e.aliases.concat(e.tags).some(word => word.toLowerCase().includes(q)))
            return found.filter(e => (e.emoji in kept)).concat(found.filter(e => !(e.emoji in kept))).slice(0, config.most)
                .map(e => row(e.emoji, e.name, `${e.group}${(e.emoji in kept) ? " - pinned" : ""} - press Enter to copy`))
        }
    }
}

const FIRST = ["New York", "London", "Paris", "Berlin", "Tokyo", "Shanghai", "Sydney", "Dubai", "Mumbai", "São Paulo", "Los Angeles", "Singapore"]
function apart(minutes) {
    if (!minutes) return "same as local"
    const n = Math.abs(minutes)
    return `${Math.floor(n / 60)}h${n % 60 ? ` ${n % 60}m` : ""} ${minutes > 0 ? "ahead" : "behind"}`
}
function offset(minutes) { const n = Math.abs(minutes); return `UTC${minutes < 0 ? "-" : "+"}${Math.floor(n / 60)}${n % 60 ? ":" + S.pad(n % 60) : ""}` }
function clock(host) {
    const icon = "clock", zones = Object.values(Lists.CITIES).filter((zone, i, all) => all.indexOf(zone) === i)
    const pins = () => Array.from(host.kept("world_clock_pins") ?? []).filter(city => (city in Lists.CITIES))
    return {
        name: "World Clock", placeholder: "Search cities or timezones...", icon, match: () => false,
        results(query) {
            // Windows knows how far each is from UTC today
            const far = host.cached("zones", 600000, done => host.ask("zones", zones, rows => done(rows[0]?.map(Number) ?? [])))
            if (!far) return [{ title: "Loading time zones...", icon, loading: true }]
            if (!far.length) return [{ title: "Time zones unavailable", icon }]
            const q = query.toLowerCase(), pinned = pins(), now = new Date()
            const list = q ? Object.keys(Lists.CITIES).filter(city => city.toLowerCase().includes(q) || Lists.CITIES[city].toLowerCase().includes(q)) : pinned.length ? pinned : FIRST
            return list.filter(city => pinned.includes(city)).concat(list.filter(city => !pinned.includes(city))).map(city => {
                const minutes = far[1 + zones.indexOf(Lists.CITIES[city])], there = S.utc(new Date(now.getTime() + minutes * 60000))
                const time = S.time("%I:%M %p", there).replace(/^0/, ""), date = S.time("%a, %b %d", there), pin = pinned.includes(city)
                const copy = () => host.copy(`${city}: ${time}, ${date} (${offset(minutes)})`)
                return { title: `${city} - ${time}`, description: `${date} - ${offset(minutes)} (${apart(minutes - far[0])})${pin ? " - pinned" : ""}`, icon,
                    run() { copy(); return true }, menu: [{ label: "Copy time", run: copy }, { label: pin ? "Unpin city" : "Pin city", run() {
                        host.keep("world_clock_pins", pin ? pinned.filter(other => other !== city) : pinned.concat(city))
                        return false
                    } }] }
            })
        }
    }
}

const WORDS = ("lorem ipsum dolor sit amet consectetur adipiscing elit sed do eiusmod tempor incididunt ut labore et dolore magna aliqua ut enim ad minim veniam " +
    "quis nostrud exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat duis aute irure dolor in reprehenderit in voluptate velit esse " +
    "cillum dolore eu fugiat nulla pariatur excepteur sint occaecat cupidatat non proident sunt in culpa qui officia deserunt mollit anim id est laborum").split(" ")
const DEV = { uuid: ["UUID Generator", "Generate random UUID v4 values"], hash: ["Hash Generator", "MD5, SHA1, SHA256, SHA512 hashes of text"],
    base64: ["Base64 Encode/Decode", "Encode or decode Base64 strings"], url: ["URL Encode/Decode", "Percent-encode or decode URL strings"],
    jwt: ["JWT Decoder", "Decode JWT token payload (no verification)"], lorem: ["Lorem Ipsum", "Generate placeholder text"],
    ts: ["Timestamp Converter", "Convert between unix timestamps and dates"], pw: ["Password Generator", "Generate secure random passwords"] }
const between = (low, high) => low + Math.floor(Math.random() * (high - low + 1))
function lorem(count) { const text = Array.from({ length: count }, () => WORDS[between(0, WORDS.length - 1)]).join(" "); return text[0].toUpperCase() + text.slice(1) + "." }
const paragraph = () => Array.from({ length: between(4, 8) }, () => lorem(between(6, 15))).join(" ")
const short = text => text.length > 80 ? text.slice(0, 80) + "..." : text
const BASE = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
function encode64(text) {
    const bytes = unescape(encodeURIComponent(text))
    let out = ""
    for (let i = 0; i < bytes.length; i += 3) {
        const n = bytes.charCodeAt(i) << 16 | (bytes.charCodeAt(i + 1) || 0) << 8 | (bytes.charCodeAt(i + 2) || 0)
        out += BASE[n >> 18] + BASE[n >> 12 & 63] + (i + 1 < bytes.length ? BASE[n >> 6 & 63] : "=") + (i + 2 < bytes.length ? BASE[n & 63] : "=")
    }
    return out
}
// Text, or null when it is none
function decode64(text) {
    text = text.replace(/-/g, "+").replace(/_/g, "/").replace(/=+$/, "")
    if (!text || /[^A-Za-z0-9+/]/.test(text) || text.length % 4 === 1) return null
    let bits = 0, held = 0, out = ""
    for (const c of text) {
        held = (held << 6 | BASE.indexOf(c)) & 0xffffff
        bits += 6
        if (bits >= 8) { bits -= 8; out += String.fromCharCode(held >> bits & 255) }
    }
    try { return decodeURIComponent(escape(out)) } catch (e) { return null }
}
// Evenly from bytes: those that would favour the first letters are left out
function letters(bytes, set, count) {
    let out = ""
    const most = 256 - 256 % set.length
    while (out.length < count && bytes.length) { const b = bytes.shift(); if (b < most) out += set[b % set.length] }
    return out
}
function dates(text) {
    const typed = /^(\d{4})([-\/])(\d\d?)\2(\d\d?)(?: (\d\d?):(\d\d):(\d\d))?$/.exec(text)
    if (!typed) return NaN
    const [, y, , m, d, h = 0, min = 0, s = 0] = typed, at = Date.UTC(y, m - 1, d, h, min, s)
    return new Date(at).getUTCMonth() === m - 1 && h < 24 && min < 60 && s < 60 ? at / 1000 : NaN
}
function developer(host) {
    const icon = "dev-tools", make = S.copied(host, icon)
    const bytes = (count, then) => {
        const hex = host.cached("random", 86400000, done => host.ask("random", [count], rows => done(rows[0]?.[0] ?? "")))
        return hex ? then(hex.match(/../g).map(x => parseInt(x, 16))) : hex === undefined ? [{ title: "Working...", icon, loading: true }] : []
    }
    const seconds = d => S.time("%Y-%m-%d %H:%M:%S", d), iso = d => S.time("%Y-%m-%dT%H:%M:%S", S.utc(d)) + "+00:00"
    const runs = {
        uuid: arg => bytes(4096, all => Array.from({ length: /^\d+$/.test(arg) ? Math.min(Number(arg), 20) : 5 }, (_, i) => {
            const b = all.slice(i * 16, i * 16 + 16)
            b[6] = b[6] & 15 | 64
            b[8] = b[8] & 63 | 128
            const text = b.map(x => S.pad(x.toString(16))).join("").replace(/^(.{8})(.{4})(.{4})(.{4})/, "$1-$2-$3-$4-")
            return make(text, "Click to copy UUID v4", text)
        })),
        hash(arg) {
            if (!arg) return [make("Type text after 'hash'", "e.g. dev hash hello world")]
            const all = host.cached("hash:" + arg, 600000, done => host.ask("hash", [arg], rows => done(rows[0] ?? [])))
            return all ? all.map((text, i) => make(text, ["MD5", "SHA1", "SHA256", "SHA512"][i] + " - Click to copy", text)) : null
        },
        base64(arg) {
            if (!arg) return [make("Type text after 'base64'", "Encodes to Base64. Paste Base64 to decode.")]
            const text = decode64(arg), whole = arg.length % 4 === 0 ? text : null
            return [make(encode64(arg), "Base64 Encoded - Click to copy", encode64(arg))].concat(whole ? make(whole, "Base64 Decoded - Click to copy", whole) : [])
        },
        url(arg) {
            if (!arg) return [make("Type text after 'url'", "URL encode/decode a string")]
            const text = encodeURIComponent(arg).replace(/[!'()*]/g, c => "%" + c.charCodeAt(0).toString(16).toUpperCase())
            let back = arg
            try { back = decodeURIComponent(arg) } catch (e) {}
            return [make(text, "URL Encoded - Click to copy", text)].concat(back !== arg ? make(back, "URL Decoded - Click to copy", back) : [])
        },
        jwt(arg) {
            if (!arg) return [make("Paste a JWT token after 'jwt'", "Decodes the payload (no verification)")]
            const parts = arg.split(".")
            if (parts.length < 2) return [make("Invalid JWT", "Expected header.payload.signature format")]
            const payload = S.parse(decode64(parts[1]) ?? "")
            if (!payload || typeof payload !== "object") return [make("Failed to decode JWT", "Make sure the token is valid")]
            return [make("JWT Payload", "Click to copy decoded JSON", JSON.stringify(payload, null, 2))].concat(Object.keys(payload).map(key => {
                const value = payload[key], text = typeof value === "object" ? JSON.stringify(value) : String(value)
                const date = ["exp", "iat", "nbf"].includes(key) && typeof value === "number" ? ` (${seconds(S.utc(new Date(value * 1000)))} UTC)` : ""
                return make(`${key}: ${text}${date}`, "Click to copy value", text)
            }))
        },
        lorem: () => [1, 2, 3, 5].map(n => { const text = Array.from({ length: n }, paragraph).join("\n\n"); return make(`${n} paragraph${n > 1 ? "s" : ""}`, short(text), text) })
            .concat([10, 25, 50].map(n => { const text = lorem(n); return make(n + " words", short(text), text) })),
        ts(arg) {
            const now = new Date(), unix = Math.floor(now.getTime() / 1000)
            const out = [make("Now: " + unix, seconds(S.utc(now)) + " UTC", unix), make("Now (ms): " + now.getTime(), "Millisecond timestamp", now.getTime()),
                make("ISO 8601: " + iso(now), "Click to copy", iso(now))]
            if (/^-?\d+(\.\d+)?$/.test(arg)) {
                const at = Number(arg) > 1e12 ? Number(arg) / 1000 : Number(arg), d = new Date(at * 1000)
                if (!isNaN(d)) out.push(make("UTC: " + seconds(S.utc(d)), `Unix ${Math.floor(at)} - Click to copy`, seconds(S.utc(d)) + " UTC"),
                    make("Local: " + seconds(d), "Local timezone - Click to copy", seconds(d)), make("ISO: " + iso(d), "Click to copy ISO 8601", iso(d)))
            } else if (!isNaN(dates(arg))) out.push(make("Unix: " + dates(arg), `From ${arg} - Click to copy`, dates(arg)), make("Milliseconds: " + dates(arg) * 1000, "Click to copy", dates(arg) * 1000))
            return out
        },
        pw: arg => bytes(4096, all => {
            const count = /^\d+$/.test(arg) ? Math.max(4, Math.min(Number(arg), 128)) : 16
            const small = "abcdefghijklmnopqrstuvwxyz", plain = small + small.toUpperCase() + "0123456789"
            const full = letters(all, plain + "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~", count), simple = letters(all, plain, count), hex = letters(all, "0123456789abcdef", count)
            const phrase = [0, 1, 2, 3].map(() => letters(all, small, 4 + all.shift() % 4)).join("-")
            return [make(full, `Full (${count} chars) - letters, digits, symbols`, full), make(simple, `Alphanumeric (${count} chars) - letters, digits`, simple),
                make(hex, `Hex (${count} chars)`, hex), make(phrase, "Passphrase - 4 random words", phrase)]
        })
    }
    return { name: "Developer Tools", placeholder: "Pick a tool or type a command...", icon, match: () => true,
        results: query => S.tools(DEV, icon, query, runs) }
}

const NET = { info: ["My Interfaces", "Show local network interfaces with IP and MAC"], public: ["Public IP", "Fetch your external IP address (online)"],
    calc: ["Subnet Calculator", "Calculate network, broadcast, host range from CIDR"], check: ["IP Check", "Analyze an IP address (type, class, binary, hex)"],
    dns: ["DNS Lookup", "Resolve a hostname to IP addresses"], mac: ["MAC Addresses", "List MAC addresses of all network adapters"] }
// An address as a list of 8 or 16 bit parts, or null
function address(text) {
    const four = /^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/.exec(text)
    if (four) { const parts = four.slice(1).map(Number); return parts.every((x, i) => x < 256 && String(x) === four[i + 1]) ? parts : null }
    const halves = text.toLowerCase().split("::")
    if (!text.includes(":") || halves.length > 2) return null
    const read = half => {
        const parts = half ? half.split(":") : [], last = parts[parts.length - 1]
        if (last?.includes(".")) { const v4 = address(last); if (!v4 || v4.length !== 4) return [NaN]; parts.splice(-1, 1, (v4[0] << 8 | v4[1]).toString(16), (v4[2] << 8 | v4[3]).toString(16)) }
        return parts.map(x => /^[\da-f]{1,4}$/.test(x) ? parseInt(x, 16) : NaN)
    }
    const [a, b] = halves.map(read), gap = 8 - a.length - (b?.length ?? 0)
    if (b ? gap < 1 : gap) return null
    const all = b ? a.concat(new Array(gap).fill(0), b) : a
    return all.some(isNaN) ? null : all
}
function written(parts) {
    if (parts.length === 4) return parts.join(".")
    const text = parts.map(x => x.toString(16)).join(":")
    // The longest run of zeros, the first of equals
    const runs = S.sorted(text.match(/(?:^|:)0(?::0)+(?=:|$)/g) ?? [], (x, y) => y.replace(/^:/, "").length - x.replace(/^:/, "").length)
    if (!runs.length) return text
    const at = text.indexOf(runs[0])
    return text.slice(0, at) + "::" + text.slice(at + runs[0].length).replace(/^:/, "")
}
// Whole numbers of any size, as text: JavaScript here has no BigInt
function decimal(parts, base) {
    let digits = [0]
    for (const part of parts) {
        let carry = part
        for (let i = 0; i < digits.length; i++) { const n = digits[i] * base + carry; digits[i] = n % 1e7; carry = Math.floor(n / 1e7) }
        for (; carry; carry = Math.floor(carry / 1e7)) digits.push(carry % 1e7)
    }
    return digits.reverse().map((x, i) => i ? S.pad(x, 7) : String(x)).join("")
}
function kind(p) {
    const inside = (first, bits) => { const size = p.length === 4 ? 8 : 16; return first.every((x, i) => { const n = Math.max(0, Math.min(size, bits - i * size)); return p[i] >> size - n === x >> size - n }) }
    const any = list => list.some(([first, bits]) => inside(first, bits))
    const [local, link, own, many, later] = p.length === 4
        ? [[[[127], 8]], [[[169, 254], 16]], [[[10], 8], [[172, 16], 12], [[192, 168], 16], [[0], 8], [[192, 0, 0], 24], [[192, 0, 2], 24], [[198, 18], 15], [[198, 51, 100], 24], [[203, 0, 113], 24]], [[[224], 4]], [[[240], 4]]]
        : [[[[0, 0, 0, 0, 0, 0, 0, 1], 128]], [[[0xfe80], 10]], [[[0xfc00], 7], [[0x2001, 0xdb8], 32], [[0, 0, 0, 0, 0, 0, 0, 0], 128]], [[[0xff00], 8]], []]
    return any(local) ? ["Loopback", "Loopback address"] : any(link) ? ["Link-Local", "Link-local address"] : any(own) ? ["Private", "Not reached from the internet"]
        : any(many) ? ["Multicast", "Multicast address"] : any(later) ? ["Reserved", "Reserved address"] : ["Public", "Globally routable address"]
}
function subnet(text) {
    const typed = /^([^\/\s]+)(?:\/(\d{1,3}|\d+\.\d+\.\d+\.\d+))?$/.exec(text), at = typed && address(typed[1])
    if (!at) return null
    const size = at.length === 4 ? 8 : 16, all = size * at.length
    let bits = typed[2] === undefined ? all : Number(typed[2])
    if (isNaN(bits)) {
        const mask = address(typed[2])?.map(x => S.pad(x.toString(2), 8)).join("")
        if (!mask || /01/.test(mask)) return null
        bits = mask.split("1").length - 1
    }
    if (bits > all) return null
    const masks = at.map((_, i) => { const n = Math.max(0, Math.min(size, bits - i * size)); return ((1 << size) - 1) ^ ((1 << size - n) - 1) })
    return { bits, all, first: at.map((x, i) => x & masks[i]), last: at.map((x, i) => x & masks[i] | ((1 << size) - 1) ^ masks[i]), mask: masks, wild: masks.map(x => ((1 << size) - 1) ^ x) }
}
function network(host) {
    const icon = "ip-info", make = S.copied(host, icon)
    const adapters = () => host.cached("adapters", 5000, done => host.ask("adapters", [""], done))
    const label = (name, text) => make(`${name}: ${text}`, "Click to copy", text)
    const runs = {
        info() {
            const rows = adapters()
            if (!rows) return null
            if (rows.length < 2) return [make("No network interfaces found", "Could not read the network adapters")]
            return rows.slice(1).reduce((out, [name, about, v4, mask, v6, mac]) => out.concat(
                make(about ? `${name} (${about.slice(0, 40)})` : name, [v4, mask && "mask " + mask, mac].filter(x => x).join(" | "), v4 || mac || name),
                v6 ? make("  IPv6: " + v6, name + " - Click to copy", v6) : []), [make("Hostname: " + rows[0][0], "Click to copy", rows[0][0])])
        },
        mac() {
            const rows = adapters()
            if (!rows) return null
            const some = rows.slice(1).filter(row => row[5])
            return some.length ? some.map(([name, about, , , , mac]) => make(`${name}: ${mac}`, about || name, mac)) : [make("No MAC addresses found", "Could not read network adapters")]
        },
        public() {
            const found = host.cached("public-ip", 60000, done => host.get("http://ip-api.com/json/?fields=query,isp,org,city,regionName,country,timezone,as", (status, text) => done(S.parse(text) ?? {})))
            if (!found) return [{ title: "Fetching public IP...", icon, loading: true }]
            if (!found.query) return [make("Could not fetch public IP", "Check your internet connection")]
            const place = [found.city, found.regionName, found.country].filter(x => x).join(", ")
            return [["Public IP", found.query], ["ISP", found.isp], ["Organization", found.org !== found.isp && found.org], ["Location", place], ["Timezone", found.timezone], ["AS", found.as]]
                .filter(row => row[1]).map(row => label(...row))
        },
        calc(arg) {
            if (!arg) return [make("Type a CIDR notation after 'calc'", "e.g. ip calc 192.168.1.0/24")]
            const net = subnet(arg)
            if (!net) return [make("Invalid CIDR notation", `Could not parse '${arg}'`)]
            const four = net.all === 32, first = written(net.first), last = written(net.last), out = [make("Network: " + first, "/" + net.bits, first)]
            if (four) out.push(label("Broadcast", last), make("Netmask: " + written(net.mask), "Wildcard: " + written(net.wild), written(net.mask)), label("Wildcard", written(net.wild)))
            const total = decimal([1].concat(new Array(net.all - net.bits).fill(0)), 2), hosts = four && net.bits < 31 ? String(Number(total) - 2) : total
            out.push(make("Total Hosts: " + S.grouped(hosts), "Total addresses: " + S.grouped(total), hosts))
            if (four && net.bits < 31) out.push(label("Host Range", `${written(net.first.slice(0, 3).concat(net.first[3] + 1))} - ${written(net.last.slice(0, 3).concat(net.last[3] - 1))}`))
            return out.concat(label("CIDR", first + "/" + net.bits))
        },
        check(arg) {
            if (!arg) return [make("Type an IP address after 'check'", "e.g. ip check 192.168.1.1")]
            const p = address(arg)
            if (!p) return [make("Invalid IP address", `Could not parse '${arg}'`)]
            const four = p.length === 4, [type, about] = kind(p), hex = p.map(x => S.pad(x.toString(16), four ? 2 : 4))
            return [make(written(p), "Version: IPv" + (four ? 4 : 6), written(p)), make("Type: " + type, about, type)].concat(four ? [
                label("Class", p[0] < 128 ? "A" : p[0] < 192 ? "B" : p[0] < 224 ? "C" : p[0] < 240 ? "D (Multicast)" : "E (Reserved)"),
                label("Binary", p.map(x => S.pad(x.toString(2), 8)).join(".")), label("Hex", hex.join(".").toUpperCase())] : label("Expanded", hex.join(":")),
                label("Integer", decimal(p, four ? 256 : 65536)),
                label("Reverse DNS", four ? p.slice().reverse().join(".") + ".in-addr.arpa" : hex.join("").split("").reverse().join(".") + ".ip6.arpa"))
        },
        dns(arg) {
            if (!arg) return [make("Type a hostname after 'dns'", "e.g. ip dns google.com")]
            // Not for every letter typed
            const rows = host.settled("dns", arg) ? host.cached("dns:" + arg, 60000, done => host.ask("dns", [arg], done)) : undefined
            if (!rows) return [{ title: "Looking up " + arg + "...", icon, loading: true }]
            if (!rows.length) return [make(`Could not resolve '${arg}'`, "DNS lookup failed")]
            const count = v => rows.filter(row => row[0] === v).length
            return [make("DNS: " + arg, `Found ${count("4")} IPv4, ${count("6")} IPv6 addresses`, arg)].concat(S.sorted(rows, (a, b) => a[0] - b[0]).map(([v, ip]) => label("IPv" + v, ip)))
        }
    }
    return { name: "IP / Network Info", placeholder: "Pick a tool or type a command...", icon, match: () => true,
        results: query => S.tools(NET, icon, query, runs) }
}
