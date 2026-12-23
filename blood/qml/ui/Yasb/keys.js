.pragma library
// Key combinations such as "ctrl+shift+f1", as RegisterHotKey takes them.
const MODIFIERS = { alt: 1, ctrl: 2, control: 2, shift: 4, win: 8, windows: 8, "super": 8, meta: 8 }
const KEYS = { space: 0x20, tab: 0x09, enter: 0x0D, "return": 0x0D, esc: 0x1B, escape: 0x1B, backspace: 0x08, "delete": 0x2E, del: 0x2E,
    insert: 0x2D, ins: 0x2D, home: 0x24, end: 0x23, pageup: 0x21, pgup: 0x21, pagedown: 0x22, pgdn: 0x22, left: 0x25, up: 0x26,
    right: 0x27, down: 0x28, pause: 0x13, capslock: 0x14, caps: 0x14, numlock: 0x90, scrolllock: 0x91, printscreen: 0x2C, prtsc: 0x2C,
    multiply: 0x6A, add: 0x6B, subtract: 0x6D, decimal: 0x6E, divide: 0x6F, semicolon: 0xBA, equal: 0xBB, equals: 0xBB, comma: 0xBC,
    minus: 0xBD, period: 0xBE, slash: 0xBF, backquote: 0xC0, grave: 0xC0, bracketleft: 0xDB, backslash: 0xDC, bracketright: 0xDD, quote: 0xDE }

// { modifiers, key }, or null
function parse(text) {
    let modifiers = 0, key = 0
    for (const part of String(text).toLowerCase().split("+").map(part => part.trim()).filter(part => part)) {
        if (MODIFIERS[part]) { modifiers |= MODIFIERS[part]; continue }
        if (key) return null
        const pad = /^numpad([0-9])$/.exec(part), f = /^f([0-9]{1,2})$/.exec(part)
        key = KEYS[part] ?? (pad ? 0x60 + Number(pad[1]) : f && f[1] >= 1 && f[1] <= 24 ? 0x6F + Number(f[1])
            : /^[a-z0-9]$/.test(part) ? part.toUpperCase().charCodeAt(0) : 0)
        if (!key) return null
    }
    return key ? { modifiers, key } : null
}
