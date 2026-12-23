.pragma library
// SHA-256 of text as base64, which OBS's sign-in needs and Qt's JavaScript lacks.
const ALPHABET = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"

// The first 32 bits after the point of the cube roots of the first 64 primes, and of the square roots of the first 8
const primes = []
for (let n = 2; primes.length < 64; ++n) if (primes.every(p => n % p)) primes.push(n)
const part = x => Math.floor((x - Math.floor(x)) * 4294967296) | 0
const K = primes.map(p => part(Math.cbrt(p)))
const START = primes.slice(0, 8).map(p => part(Math.sqrt(p)))

function utf8(text) { return Array.from(unescape(encodeURIComponent(text)), c => c.charCodeAt(0)) }

function digest(bytes) {
    const data = bytes.concat([0x80])
    while (data.length % 64 !== 56) data.push(0)
    const bits = bytes.length * 8
    for (let i = 7; i >= 0; --i) data.push(Math.floor(bits / Math.pow(256, i)) % 256)
    const turn = (x, n) => (x >>> n) | (x << (32 - n))
    const h = START.slice()
    for (let at = 0; at < data.length; at += 64) {
        const w = []
        for (let i = 0; i < 64; ++i) {
            if (i < 16) {
                const b = at + i * 4
                w.push((data[b] << 24) | (data[b + 1] << 16) | (data[b + 2] << 8) | data[b + 3])
                continue
            }
            const x = w[i - 15], y = w[i - 2]
            w.push((w[i - 16] + (turn(x, 7) ^ turn(x, 18) ^ (x >>> 3)) + w[i - 7] + (turn(y, 17) ^ turn(y, 19) ^ (y >>> 10))) | 0)
        }
        let [a, b, c, d, e, f, g, last] = h
        for (let i = 0; i < 64; ++i) {
            const one = (last + (turn(e, 6) ^ turn(e, 11) ^ turn(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i]) | 0
            const two = ((turn(a, 2) ^ turn(a, 13) ^ turn(a, 22)) + ((a & b) ^ (a & c) ^ (b & c))) | 0
            last = g; g = f; f = e; e = (d + one) | 0
            d = c; c = b; b = a; a = (one + two) | 0
        }
        ;[a, b, c, d, e, f, g, last].forEach((x, i) => h[i] = (h[i] + x) | 0)
    }
    const out = []
    for (const x of h) out.push((x >>> 24) & 255, (x >>> 16) & 255, (x >>> 8) & 255, x & 255)
    return out
}
function base64(bytes) {
    let out = ""
    for (let i = 0; i < bytes.length; i += 3) {
        const n = (bytes[i] << 16) | ((bytes[i + 1] ?? 0) << 8) | (bytes[i + 2] ?? 0)
        out += ALPHABET[n >> 18] + ALPHABET[(n >> 12) & 63] + (i + 1 < bytes.length ? ALPHABET[(n >> 6) & 63] : "=")
            + (i + 2 < bytes.length ? ALPHABET[n & 63] : "=")
    }
    return out
}
function sha256(text) { return base64(digest(utf8(text))) }
// The answer to OBS's challenge
function authentication(password, salt, challenge) { return sha256(sha256(password + salt) + challenge) }
