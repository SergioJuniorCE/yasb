.pragma library
.import "shared.js" as S
// Sums, units and money.

// Calculator: a small parser, as nothing typed may run as code
const NAMES = { pi: Math.PI, e: Math.E }
const CALLS = {
    abs: Math.abs, min: Math.min, max: Math.max, sqrt: Math.sqrt, sin: Math.sin, cos: Math.cos, tan: Math.tan, ceil: Math.ceil, floor: Math.floor,
    log2: Math.log2, log10: Math.log10, pow: Math.pow, sum: (...all) => all.reduce((a, b) => a + b, 0),
    log: (x, base) => base === undefined ? Math.log(x) : Math.log(x) / Math.log(base),
    round: (x, digits = 0) => { const by = Math.pow(10, digits), n = x * by, down = Math.floor(n), half = n - down === 0.5; return (half ? down + Math.abs(down % 2) : Math.round(n)) / by }
}
function calculate(text) {
    const parts = text.replace(/\^/g, "**").match(/\*\*|\/\/|\d+\.?\d*(?:e[+-]?\d+)?|\.\d+(?:e[+-]?\d+)?|[a-z_]\w*|\S/gi) || []
    let at = 0
    const take = part => parts[at] === part && ++at > 0
    const fail = () => { throw new Error("not a sum") }
    function sum() {
        let left = product()
        for (;;) {
            if (take("+")) left += product()
            else if (take("-")) left -= product()
            else return left
        }
    }
    function product() {
        let left = signed()
        for (;;) {
            if (take("*")) left *= signed()
            else if (take("//")) left = Math.floor(left / divisor())
            else if (take("/")) left /= divisor()
            // With the sign of the divisor, like Python's
            else if (take("%")) { const by = divisor(); left = ((left % by) + by) % by }
            else return left
        }
    }
    function divisor() { return signed() || fail() }
    function signed() { return take("-") ? -signed() : take("+") ? signed() : power() }
    function power() {
        const base = atom()
        if (!take("**")) return base
        const to = signed()
        return Math.abs(to) > 10000 ? 0 : Math.pow(base, to)
    }
    function atom() {
        if (take("(")) { const inside = sum(); return take(")") ? inside : fail() }
        const part = parts[at++] ?? fail()
        if (/^[\d.]/.test(part) && isFinite(part)) return Number(part)
        if (take("(")) {
            if (!Object.prototype.hasOwnProperty.call(CALLS, part)) fail()
            const all = []
            do all.push(sum()); while (take(","))
            return take(")") ? CALLS[part](...all) : fail()
        }
        return Object.prototype.hasOwnProperty.call(NAMES, part) ? NAMES[part] : fail()
    }
    const out = sum()
    if (at !== parts.length || !isFinite(out)) fail()
    return out
}
function shown(value) { return Number.isInteger(value) && Math.abs(value) < 1e15 ? value.toFixed(0).replace("-0", "0") : S.general(value) }
function calculator(host) {
    const icon = "calculator"
    return {
        name: "Calculator", placeholder: "Type a math expression...", icon,
        match: text => /^[\d\s+\-*/.()%^,a-z]+$/i.test(text) && /\d/.test(text) && /[+\-*/%^]|sqrt|sin|cos|log/i.test(text),
        results(query) {
            if (!query) return [{ title: "Type a math expression", description: "e.g. 2+2, sqrt(144), 15% of 200", icon }]
            try {
                const share = /^([\d.]+)\s*%\s*of\s+([\d.,]+)$/i.exec(query)
                // Thousands' commas go; those between arguments stay
                const text = query.replace(/(\d),(?=\d{3}(?!\d))/g, "$1")
                const value = shown(share ? Number(share[1]) / 100 * Number(share[2].replace(/,/g, "")) : calculate(text))
                return [{ title: value, description: query + " - press Enter to copy", icon, run: () => { host.copy(value); return true } }]
            } catch (e) {
                return [{ title: query, description: "Continue typing a valid expression", icon }]
            }
        }
    }
}

// Each unit: its name, how many of the base it is, and what people type for it
const UNITS = {
    Length: [["Millimeters", 0.001, "mm millimeter millimeters"], ["Centimeters", 0.01, "cm centimeter centimeters"], ["Meters", 1, "m meter meters"],
        ["Kilometers", 1000, "km kilometer kilometers"], ["Inches", 0.0254, "in inch inches"], ["Feet", 0.3048, "ft foot feet"],
        ["Yards", 0.9144, "yd yard yards"], ["Miles", 1609.344, "mi mile miles"], ["Nautical miles", 1852, "nmi"]],
    Weight: [["Milligrams", 0.001, "mg milligram milligrams"], ["Grams", 1, "g gram grams"], ["Kilograms", 1000, "kg kilogram kilograms"],
        ["Metric tons", 1e6, "t ton tons"], ["Ounces", 28.349523125, "oz ounce ounces"], ["Pounds", 453.59237, "lb lbs pound pounds"], ["Stones", 6350.29318, "st stone stones"]],
    Volume: [["Milliliters", 0.001, "ml milliliter milliliters"], ["Liters", 1, "l liter liters"], ["Gallons (US)", 3.785411784, "gal gallon gallons"],
        ["Quarts (US)", 0.946352946, "qt quart quarts"], ["Pints (US)", 0.473176473, "pt pint pints"], ["Cups (US)", 0.2365882365, "cup cups"],
        ["Fluid ounces (US)", 0.0295735295625, "floz fl_oz"], ["Tablespoons", 0.01478676478125, "tbsp tablespoon tablespoons"], ["Teaspoons", 0.00492892159375, "tsp teaspoon teaspoons"]],
    Speed: [["m/s", 1, "m/s"], ["km/h", 1 / 3.6, "km/h kmh kph"], ["mph", 0.44704, "mph"], ["Knots", 1852 / 3600, "knot knots kn"], ["ft/s", 0.3048, "ft/s"]],
    Data: [["Bytes", 1, "b byte bytes"], ["Kilobytes", 1024, "kb kilobyte kilobytes"], ["Megabytes", Math.pow(1024, 2), "mb megabyte megabytes"],
        ["Gigabytes", Math.pow(1024, 3), "gb gigabyte gigabytes"], ["Terabytes", Math.pow(1024, 4), "tb terabyte terabytes"], ["Petabytes", Math.pow(1024, 5), "pb petabyte petabytes"]],
    Time: [["Milliseconds", 0.001, "ms millisecond milliseconds"], ["Seconds", 1, "s sec second seconds"], ["Minutes", 60, "min minute minutes"],
        ["Hours", 3600, "h hr hour hours"], ["Days", 86400, "d day days"], ["Weeks", 604800, "wk week weeks"], ["Years", 31557600, "yr year years"]]
}
const HEAT = [["Celsius", "c celsius", c => c, c => c], ["Fahrenheit", "f fahrenheit", f => (f - 32) * 5 / 9, c => c * 9 / 5 + 32],
    ["Kelvin", "k kelvin", k => k - 273.15, c => c + 273.15]]
function unit(typed) {
    const key = typed.toLowerCase().trim().replace(/\s+/g, "_")
    const heat = HEAT.find(h => h[1].split(" ").includes(key))
    if (heat) return { kind: "Temperature", name: heat[0], from: heat[2], to: heat[3] }
    for (const kind in UNITS) {
        const found = UNITS[kind].find(u => u[2].split(" ").includes(key))
        if (found) return factor(kind, found)
    }
    return null
}
function factor(kind, u) { return { kind, name: u[0], from: x => x * u[1], to: x => x / u[1] } }
function amount(value) {
    // Away from what floating point leaves behind
    value = Number(value.toPrecision(12))
    const size = Math.abs(value)
    if (value === 0) return "0"
    if (size >= 1e12 || size < 1e-6) return S.general(value)
    if (Number.isInteger(value)) return S.grouped(String(value))
    return S.grouped(S.trimmed(value.toFixed(size < 0.01 ? 6 : 4)))
}
function units(host) {
    const icon = "unit"
    return {
        name: "Unit Converter", placeholder: "Convert units, e.g. 10 kg to lb...", icon, match: () => false,
        results(query) {
            if (!query) return [{ title: "Unit Converter", description: "e.g. 10 kg to lb, 100 mi to km, 72 f to c, 1 gb to mb", icon }]
            const typed = /^(-?[\d.,]+)\s*([a-z/\s]+?)(?:\s+(?:to|in|as|->)\s+([a-z/\s]+?))?$/i.exec(query)
            const value = typed ? Number(typed[1].replace(/,/g, "")) : NaN
            if (isNaN(value)) return [{ title: "Invalid format", description: "Try: 10 kg to lb, 100 f to c, 500 mb to gb", icon }]
            const from = unit(typed[2])
            if (!from) return [{ title: "Unknown unit: " + typed[2], description: "Supported: length, weight, volume, speed, data, time, temperature", icon }]
            let targets
            if (typed[3]) {
                const to = unit(typed[3])
                if (to?.kind !== from.kind)
                    return [{ title: `Cannot convert ${from.name} to ${typed[3]}`, description: `Both units must be in the same category (${from.kind})`, icon }]
                targets = [to]
            } else {
                targets = (from.kind === "Temperature" ? HEAT.map(h => ({ name: h[0], to: h[3] })) : UNITS[from.kind].map(u => factor(from.kind, u)))
                    .filter(u => u.name !== from.name).slice(0, 6)
            }
            return targets.map(to => {
                const text = amount(to.to(from.from(value)))
                return { title: text + " " + to.name, description: `${amount(value)} ${from.name} - press Enter to copy`, icon, run: () => { host.copy(text); return true } }
            })
        }
    }
}

const SIGNS = { USD: "$", EUR: "€", GBP: "£", JPY: "¥", CNY: "¥", CHF: "CHF", CAD: "C$", AUD: "A$", KRW: "₩", INR: "₹", BRL: "R$", TRY: "₺", PLN: "zł",
    SEK: "kr", NOK: "kr", DKK: "kr", CZK: "Kč", HUF: "Ft", RUB: "₽", THB: "฿", MXN: "Mex$", ZAR: "R", SGD: "S$", HKD: "HK$", NZD: "NZ$" }
function money(value) { return value >= 1000 ? S.grouped(value.toFixed(2)) : S.trimmed(value.toFixed(value >= 1 ? 4 : 6)) }
// The European Central Bank's, how many of each a euro is
function rates(xml) {
    const out = {}
    for (const [, code, rate] of S.all(xml, /currency=['"]([A-Z]{3})['"]\s+rate=['"]([\d.]+)['"]/g)) out[code] = Number(rate)
    return Object.keys(out).length ? out : null
}
function currency(host) {
    const icon = "currency", day = 43200000
    let tried = 0
    function known() {
        const kept = host.kept("currency_rates")
        const stamp = (kept?.timestamp ?? 0) * 1000
        if ((!kept?.rates || Date.now() - stamp > day) && Date.now() - tried > 60000) {
            tried = Date.now()
            host.get("https://www.ecb.europa.eu/stats/eurofxref/eurofxref-daily.xml", (status, text) => {
                const fresh = status === 200 ? rates(text) : null
                if (fresh) host.keep("currency_rates", { rates: fresh, timestamp: Date.now() / 1000 })
                tried = fresh ? 0 : -1
                host.refresh()
            })
            if (!kept?.rates) return undefined
        }
        return kept?.rates ? Object.assign({ EUR: 1 }, kept.rates) : null
    }
    return {
        name: "Currency Converter", placeholder: "Convert currency, e.g. 100 usd eur...", icon, match: () => true,
        results(query) {
            if (!query) return [{ title: "Type currency conversion", description: "e.g. 100 usd eur, 50 gbp jpy, usd eur", icon }]
            // -1 after a failure, which only the next opening tries again
            const all = tried === -1 ? Object.assign({ EUR: 1 }, host.kept("currency_rates")?.rates) : known()
            if (all === undefined || tried > 0) return [{ title: "Fetching exchange rates...", description: "From the European Central Bank", icon, loading: true }]
            if (!all || Object.keys(all).length < 2) return [{ title: "Currency rates unavailable", description: "No internet connection and no cached rates", icon }]
            const typed = /^([\d.,]+)?\s*([a-z]{3})(?:\s+(?:to\s+)?([a-z]{3}))?$/i.exec(query)
            if (typed && (typed[3] || all[typed[2].toUpperCase()])) {
                const source = typed[2].toUpperCase(), value = Number((typed[1] ?? "1").replace(/,/g, "")) || 1
                const targets = typed[3] ? [typed[3].toUpperCase()] : ["USD", "EUR", "GBP", "JPY", "CHF", "CAD", "AUD", "CNY"].filter(code => code !== source && all[code])
                const unknown = [source].concat(targets).find(code => !all[code])
                if (unknown) return [{ title: "Unknown currency: " + unknown, description: "Check currency code", icon }]
                return targets.map(code => {
                    const rate = all[code] / all[source], text = money(value * rate)
                    const from = Number.isInteger(value) ? S.grouped(String(value)) : S.grouped(value.toFixed(2))
                    return { title: `${SIGNS[code] ?? code}${text} ${code}`, icon, run: () => { host.copy(text); return false },
                        description: `${from} ${source} -> ${code}` + (typed[3] ? ` · Rate: ${S.trimmed(rate.toFixed(6))}` : "") }
                })
            }
            const some = /^[a-z]{1,3}$/i.test(query) ? Object.keys(all).sort().filter(code => code.startsWith(query.toUpperCase())).slice(0, 10) : []
            return some.length ? some.map(code => ({ title: code, description: `${SIGNS[code] ?? code} · Type amount and target e.g. 100 ${code.toLowerCase()} usd`, icon }))
                : [{ title: "Invalid format", description: "Use: [amount] SRC DST  e.g. 100 usd eur", icon }]
        },
        closed() { tried = 0 }
    }
}

const BUSY = { 429: "Rate limit reached. Please wait a moment.", 403: "Access denied. Your IP might be blocked.",
    418: "IP banned due to rate limit violations.", 404: "Not found. Please verify the domain in the widget's settings." }
function binance(host, config) {
    const icon = "binance", pairs = Array.from(config.pairs ?? ["BTC/USDT"]).map(pair => pair.toUpperCase())
    return {
        name: "Binance", placeholder: "Search crypto prices...", icon, match: () => true,
        results(query) {
            const got = host.cached("binance", 30000, done => host.get(`https://${config.domain ?? "api-gcp.binance.com"}/api/v3/ticker/price`, (status, text) => {
                const list = status === 200 ? S.parse(text) : null
                if (!Array.isArray(list)) return done({ error: !status ? "Check your connection, and the domain in the widget's settings." : BUSY[status] ?? `HTTP Error ${status}` })
                const prices = {}
                for (const entry of list) prices[entry.symbol] = Number(entry.price)
                done({ prices })
            }))
            if (!got) return [{ title: "Loading crypto prices...", description: "Fetching latest data from Binance", icon, loading: true }]
            if (!got.prices) return [{ title: "Crypto prices unavailable", description: "API Error: " + got.error, icon }]
            const typed = /^(\d+(?:\.\d+)?)?([kmbt](?=\s|$))?\s*(.*)$/i.exec(query.replace(/,/g, ""))
            const count = Number(typed[1] ?? 1) * ({ k: 1e3, m: 1e6, b: 1e9, t: 1e12 }[typed[1] && typed[2]?.toLowerCase()] ?? 1)
            const symbol = ((typed[1] ? "" : typed[2] ?? "") + typed[3]).toUpperCase().trim()
            const asked = /^([A-Z0-9]+)(?:\s+TO\s+|\s*\/\s*|\s+)([A-Z0-9]+)$/.exec(symbol)
            const only = asked ? asked[1] + "/" + asked[2] : ""
            const list = (only ? [only] : pairs.filter(pair => pair.includes("/") && pair.split("/")[0].includes(symbol)))
                .filter(pair => pairs.includes(pair) || got.prices[pair.replace("/", "")])
            if (!list.length) return [{ title: "No matching pairs", description: `No results for '${symbol}' in configured pairs`, icon }]
            return list.map(pair => {
                const [base, quote] = pair.split("/"), total = count * (got.prices[base + quote] ?? 0)
                const title = `${count} ${base} = ${S.grouped(total.toFixed(total > 0 && total < 0.01 ? 6 : total > 0 && total < 1 ? 4 : config.round ?? 2))} ${quote}`
                return { title, description: config.open_url ? "Open Binance" : "Copy", icon, run() {
                    if (config.open_url) host.open(`https://www.binance.com/en/trade/${base}_${quote}`)
                    host.copy(title)
                    return true
                } }
            })
        }
    }
}
