.pragma library
.import "shared.js" as S
.import "lists.js" as Lists
// Colours: every notation of one, and what to do with two. A colour is [r, g, b, a], each 0 to 255.

const clamp = (x, low, high) => Math.max(low, Math.min(high, x))
const byte = x => clamp(Math.round(x), 0, 255)
const fixed = (x, digits) => String(Number(x.toFixed(digits)))
function hex([r, g, b, a = 255]) { return "#" + (a < 255 ? [r, g, b, a] : [r, g, b]).map(x => S.pad(x.toString(16).toUpperCase())).join("") }
function hue(r, g, b, max, d) {
    if (!d) return 0
    return Math.round(60 * (max === r ? (g - b) / d + (g < b ? 6 : 0) : max === g ? (b - r) / d + 2 : (r - g) / d + 4))
}
function hsl(c) {
    const [r, g, b] = c.map(x => x / 255), max = Math.max(r, g, b), min = Math.min(r, g, b), l = (max + min) / 2, d = max - min
    return [hue(r, g, b, max, d), Math.round(d ? 100 * (l > 0.5 ? d / (2 - max - min) : d / (max + min)) : 0), Math.round(l * 100)]
}
function hsv(c) {
    const [r, g, b] = c.map(x => x / 255), max = Math.max(r, g, b), d = max - Math.min(r, g, b)
    return [hue(r, g, b, max, d), Math.round(max ? 100 * d / max : 0), Math.round(max * 100)]
}
function hwb(c) { return [hsl(c)[0], Math.round(Math.min(c[0], c[1], c[2]) / 2.55), Math.round(100 - Math.max(c[0], c[1], c[2]) / 2.55)] }
function fromHsl(h, s, l) {
    s /= 100
    l /= 100
    const a = s * Math.min(l, 1 - l)
    return [0, 8, 4].map(n => { const k = (n + h / 30) % 12; return byte(255 * (l - a * Math.max(-1, Math.min(k - 3, 9 - k, 1)))) })
}
function fromHwb(h, w, b) {
    if (w + b >= 100) { const gray = byte(255 * w / (w + b)); return [gray, gray, gray] }
    return fromHsl(h, 100, 50).map(x => byte(x * (1 - (w + b) / 100) + 2.55 * w))
}
const linear = x => (x /= 255) <= 0.04045 ? x / 12.92 : Math.pow((x + 0.055) / 1.055, 2.4)
const gamma = x => byte(255 * ((x = clamp(x, 0, 1)) <= 0.0031308 ? x * 12.92 : 1.055 * Math.pow(x, 1 / 2.4) - 0.055))
const times = (m, v) => m.map(row => row[0] * v[0] + row[1] * v[1] + row[2] * v[2])
const WHITE = [0.95047, 1, 1.08883]
const XYZ = [[0.4124564, 0.3575761, 0.1804375], [0.2126729, 0.7151522, 0.0721750], [0.0193339, 0.1191920, 0.9503041]]
const RGB = [[3.2404542, -1.5371385, -0.4985314], [-0.9692660, 1.8760108, 0.0415560], [0.0556434, -0.2040259, 1.0572252]]
function lab(c) {
    const [x, y, z] = times(XYZ, c.map(linear)).map((v, i) => (v /= WHITE[i]) > 0.008856 ? Math.cbrt(v) : 7.787 * v + 16 / 116)
    return [116 * y - 16, 500 * (x - y), 200 * (y - z)]
}
function fromLab(l, a, b) {
    const y = (l + 16) / 116
    return times(RGB, [a / 500 + y, y, y - b / 200].map((t, i) => WHITE[i] * (t * t * t > 0.008856 ? t * t * t : (t - 16 / 116) / 7.787))).map(gamma)
}
function oklab(c) {
    const lms = times([[0.4122214708, 0.5363325363, 0.0514459929], [0.2119034982, 0.6806995451, 0.1073969566], [0.0883024619, 0.2024326059, 0.7092649322]], c.map(linear)).map(Math.cbrt)
    return times([[0.2104542553, 0.7936177850, -0.0040720468], [1.9779984951, -2.4285922050, 0.4505937099], [0.0259040371, 0.7827717662, -0.8086757660]], lms)
}
function fromOklab(l, a, b) {
    const lms = times([[1, 0.3963377774, 0.2158037573], [1, -0.1055613458, -0.0638541728], [1, -0.0894841775, -1.2914855480]], [l, a, b]).map(x => x * x * x)
    return times([[4.0767416621, -3.3077115913, 0.2309699292], [-1.2684380046, 2.6097574011, -0.3413193965], [-0.0041960863, -0.7034186147, 1.7076147010]], lms).map(gamma)
}
const polar = ([l, a, b]) => [l, Math.hypot(a, b), (Math.atan2(b, a) * 180 / Math.PI + 360) % 360]
const flat = (l, c, h) => [l, c * Math.cos(h * Math.PI / 180), c * Math.sin(h * Math.PI / 180)]

// What each notation makes of its numbers, and the most each may be
const FROM = {
    rgb: [[255, 255, 255], (r, g, b) => [r, g, b]], hsl: [[360, 100, 100], fromHsl], hwb: [[360, 100, 100], fromHwb],
    lab: [[100], fromLab], lch: [[100, Infinity, 360], (l, c, h) => fromLab(...flat(l, c, h))],
    oklab: [[1], fromOklab], oklch: [[1, Infinity, 360], (l, c, h) => fromOklab(...flat(l, c, h))]
}
function parse(text) {
    text = text.trim().toLowerCase()
    const digits = /^#?([\da-f]{3,4}|[\da-f]{6}|[\da-f]{8})$/.exec(Lists.COLORS[text] ? Lists.COLORS[text].toLowerCase() : text)
    if (digits) {
        const all = digits[1].length < 5 ? digits[1].replace(/./g, "$&$&") : digits[1]
        return [0, 2, 4, 6].map(i => i < all.length ? parseInt(all.slice(i, i + 2), 16) : 255)
    }
    const typed = /^(?:(rgb|hsl|hwb|lab|lch|oklab|oklch)a?\s*\()?\s*([^()a-z]+?)\s*(\))?$/.exec(text)
    if (!typed || !!typed[1] !== !!typed[3]) return null
    const parts = typed[2].split(/\s*[,\/]\s*|\s+/).map(x => x.replace(/%$/, ""))
    const [most, make] = FROM[typed[1] ?? "rgb"]
    if (parts.length !== 3 && !(parts.length === 4 && typed[1])) return null
    const n = parts.map(x => /^-?(\d+\.?\d*|\.\d+)$/.test(x) ? Number(x) : NaN)
    if (n.some(isNaN) || n.slice(0, 3).some((x, i) => i < most.length && (x < 0 || x > most[i]))) return null
    const part = n[3] ?? 1, alpha = /%\s*\)?$/.test(text) && n.length === 4 && typed[1] === "rgb" ? part / 100 : part > 1 ? part / 255 : part
    if (alpha < 0 || alpha > 1) return null
    return make(n[0], n[1], n[2]).map(byte).concat(byte(alpha * 255))
}
function notations(c) {
    const a = Number((c[3] / 255).toFixed(2)), clear = c[3] < 255
    const comma = (name, parts) => clear ? `${name}a(${parts.join(", ")}, ${a})` : `${name}(${parts.join(", ")})`
    const space = (name, parts) => clear ? `${name}(${parts.join(" ")} / ${a})` : `${name}(${parts.join(", ")})`
    const share = ([h, s, l]) => [h, s + "%", l + "%"]
    const l = lab(c), o = oklab(c)
    const two = x => fixed(x, 2), four = x => fixed(x, 4), [ll, lc, lh] = polar(l), [ol, oc, oh] = polar(o)
    return [[hex(c), "HEX"], [comma("rgb", c.slice(0, 3)), clear ? "RGBA" : "RGB"], [comma("hsl", share(hsl(c))), clear ? "HSLA" : "HSL"],
        [comma("hsv", share(hsv(c))), clear ? "HSVA" : "HSV"], [space("hwb", share(hwb(c))), "HWB"], [space("lab", l.map(two)), "CIE LAB"],
        [space("lch", [two(ll), two(lc), two(lh)]), "CIE LCH"], [space("oklab", o.map(four)), "OKLAB"], [space("oklch", [four(ol), four(oc), two(oh)]), "OKLCH"]]
}
const light = c => { const [r, g, b] = c.map(linear); return 0.2126 * r + 0.7152 * g + 0.0722 * b }
function contrast(a, b) { const x = light(a), y = light(b); return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05) }
const BLIND = {
    Protanopia: ["No red cones", [[0.152286, 1.052583, -0.204868], [0.114503, 0.786281, 0.099216], [-0.003882, -0.048116, 1.051998]]],
    Deuteranopia: ["No green cones", [[0.367322, 0.860646, -0.227968], [0.280085, 0.672501, 0.047413], [-0.011820, 0.042940, 0.968881]]],
    Tritanopia: ["No blue cones", [[1.255528, -0.076749, -0.178779], [-0.078411, 0.930809, 0.147602], [0.004733, 0.691367, 0.303900]]],
    Achromatopsia: ["Total color blindness", [[0.2126, 0.7152, 0.0722], [0.2126, 0.7152, 0.0722], [0.2126, 0.7152, 0.0722]]]
}
const HARMONIES = { Complementary: [180], Analogous: [-30, 30], Triadic: [120, 240], "Split-Complementary": [150, 210], Tetradic: [90, 180, 270] }

function svg(inside) { return "data:image/svg+xml;utf8," + encodeURIComponent(`<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24">${inside}</svg>`) }
const swatch = c => svg(`<rect width="24" height="24" rx="5" ry="5" fill="${hex(c.slice(0, 3))}"/>`)
const both = (a, b) => svg(`<rect width="24" height="24" rx="5" ry="5" fill="${hex(b.slice(0, 3))}"/><path d="M5,0 H12 V24 H5 A5,5 0 0,1 0,19 V5 A5,5 0 0,1 5,0 Z" fill="${hex(a.slice(0, 3))}"/>`)
const rgb = c => `rgb(${c.slice(0, 3).join(", ")})`

const icon = "color"
const HELP = [["Contrast Check", "Type: contrast #fff vs #333", "contrast "], ["Mix / Blend", "Type: mix #ff0000 + #0000ff", "mix "],
    ["Lighten / Darken", "Type: lighten #ff6347 20 or darken #ff6347 20", "lighten "], ["Color Harmonies", "Type: harmony #ff6347", "harmony "],
    ["Color Blindness Simulation", "Type: blind #ff6347", "blind "]]
const HINTS = [[/^(contrast|vs)/i, "Contrast Check", "Enter two colors: contrast #ffffff vs #333333"], [/^mix/i, "Mix / Blend", "Enter two colors: mix #ff0000 + #0000ff"],
    [/^lighten/i, "Lighten", "Enter a color and amount: lighten #ff6347 20"], [/^darken/i, "Darken", "Enter a color and amount: darken #ff6347 20"],
    [/^harmon(y|ies)/i, "Color Harmonies", "Enter a color: harmony #ff6347"], [/^(blind|cvd|colorblind)/i, "Color Blindness Simulation", "Enter a color: blind #ff6347"]]
// A colour to look closer at
function to(c, description, title) { return { title: title ?? hex(c.slice(0, 3)), description, picture: swatch(c), query: hex(c.slice(0, 3)) } }
const COMMANDS = [
    [/^(?:contrast|vs)\s+(.+?)\s+(?:vs\.?|and|&)\s+(.+)$/i, 2, "Use: contrast #fff vs #333", (host, a, b) => {
        const ratio = contrast(a, b), text = ratio.toFixed(2) + ":1"
        const grade = (ratio >= 7 ? "AAA" : ratio >= 4.5 ? "AA" : "Fail") + (ratio >= 4.5 ? " - AAA Large" : ratio >= 3 ? " - AA Large" : "")
        return [{ title: text, description: "WCAG Contrast - " + grade, picture: both(a, b), run: () => { host.copy(text); return true } }]
            .concat([a, b].map(c => to(c, rgb(c) + " - press Enter to view conversions")))
    }],
    [/^mix\s+(.+?)\s+(?:and|&|\+)\s+(.+?)(?:\s+(\d+))?$/i, 2, "Use: mix #ff0000 + #0000ff", (host, a, b, count) => {
        const steps = clamp(Number(count ?? 7), 3, 20)
        return Array.from({ length: steps }, (_, i) => i / (steps - 1)).map(t => {
            const c = [0, 1, 2].map(k => byte(a[k] + (b[k] - a[k]) * t))
            return to(c, `${rgb(c)} - ${Math.round(t * 100)}% blend - press Enter to view conversions`)
        })
    }],
    [/^(lighten|darken)\s+(.+?)\s+(\d+)%?$/i, 0, "Use: lighten #ff6347 20 or darken red 30", null],
    [/^(?:blind|cvd|colorblind)\s+(.+)$/i, 1, "Use: blind #ff6347", (host, c) => {
        const before = lab(c)
        return [to(c, rgb(c) + " - Normal vision", "Original: " + hex(c.slice(0, 3)))].concat(Object.keys(BLIND).map(name => {
            const seen = times(BLIND[name][1], c.map(linear)).map(gamma), after = lab(seen)
            const far = Math.hypot(...before.map((x, i) => x - after[i]))
            const shift = far < 1 ? "No change" : far < 5 ? "Slight shift" : far < 15 ? "Moderate shift" : far < 30 ? "Strong shift" : "Very different"
            return Object.assign(to(seen, `${BLIND[name][0]} · ${shift} · ${rgb(seen)}`, `${name}: ${hex(seen)}`), { picture: both(c, seen) })
        }))
    }],
    [/^harmon(?:y|ies)\s+(.+)$/i, 1, "Use: harmony #ff6347", (host, c) => {
        const [h, s, l] = hsl(c), out = [to(c, rgb(c), "Base: " + hex(c.slice(0, 3)))]
        for (const name in HARMONIES) for (const turn of HARMONIES[name]) { const other = fromHsl((h + turn + 360) % 360, s, l); out.push(to(other, `${name} - ${rgb(other)}`)) }
        return out
    }]
]
function adjust(word, c, amount) {
    const up = word.toLowerCase() === "lighten", [h, s, l] = hsl(c), most = clamp(amount, 0, 100), steps = []
    for (let i = 10; i <= most; i += 10) steps.push(i)
    if (most % 10) steps.push(most)
    return [to(c, rgb(c), "Original: " + hex(c.slice(0, 3)))].concat(steps.map(step => {
        const other = fromHsl(h, s, clamp(l + (up ? step : -step), 0, 100))
        return to(other, `${rgb(other)} - ${up ? "Lighten" : "Darken"} ${step}%`)
    }))
}
function color(host) {
    return {
        name: "Color", placeholder: "Enter a color value...", icon, match: () => false,
        results(query) {
            if (!query) return [
                { title: "Color Converter", description: "Type a color: #hex, rgb(), hsl(), hwb(), lab(), lch(), oklab(), oklch(), or name", icon },
                { title: "Pick Color from Screen", description: "Open a magnifying loupe to pick any color from the desktop", icon: "color-picker", pick: true },
                { title: "Random Color", description: "Generate a random color with all conversions", icon, query: "random" }
            ].concat(HELP.map(([title, description, query]) => ({ title, description, icon, query })))
            if (/^random$/i.test(query)) return Array.from({ length: 20 }, () => [0, 1, 2].map(() => Math.floor(Math.random() * 256)))
                .map(c => to(c, rgb(c) + " - press Enter to view all conversions"))
            for (const [pattern, colors, help, make] of COMMANDS) {
                const typed = pattern.exec(query)
                if (!typed) continue
                const words = make ? typed.slice(1, 1 + colors) : [typed[2]], parsed = words.map(parse), bad = parsed.indexOf(null)
                if (bad >= 0) return [{ title: "Cannot parse: " + words[bad], description: help, icon }]
                return make ? make(host, ...parsed, typed[1 + colors]) : adjust(typed[1], parsed[0], Number(typed[3]))
            }
            const hint = HINTS.find(([pattern]) => pattern.test(query))
            if (hint) return [{ title: hint[1], description: hint[2], icon }]
            const c = parse(query)
            if (!c) return [{ title: "Invalid color", description: "Try: #FF550090, rgba(255,85,0,0.5), hsl(20,100,50), lab(50,0,0), oklab(0.5,0,0)", icon }]
            const [h, s] = hsl(c)
            return notations(c).map(([title, label]) => ({ title, description: label + " - press Enter to copy", picture: swatch(c), run: () => { host.copy(title); return true } }))
                .concat(Array.from({ length: 11 }, (_, i) => fromHsl(h, s, 95 - 9 * i)).map(shade => {
                    const [sh, ss, sl] = hsl(shade)
                    return to(shade, `${rgb(shade)} - hsl(${sh}, ${ss}%, ${sl}%)`)
                }))
        }
    }
}
