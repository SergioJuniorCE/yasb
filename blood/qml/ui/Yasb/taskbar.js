.pragma library

const THIS_PC = "explorer:::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"
const RECYCLE_BIN = "645FF040-5081-101B-9F08-00AA002F954E"
const STRING = '"(?:\\\\.|[^"\\\\])*"'

function item(kind, text, target, args) { return { kind, text, target, arguments: args ?? "" } }

// Pinned apps in their order, then the others as they opened, each with its windows
function apps(windows, pins, shown) {
    const found = new Map()
    for (const pin of pins) found.set(pin.id, { id: pin.id, name: pin.name, pinned: true, icon: pin.icon, windows: [] })
    for (const window of windows.filter(shown).sort((a, b) => a.opened - b.opened)) {
        if (!found.has(window.appId))
            found.set(window.appId, { id: window.appId, name: "", pinned: false, icon: window.icon, windows: [] })
        found.get(window.appId).windows.push(window)
    }
    return Array.from(found.values())
}

// Windows Terminal allows comments and trailing commas. Quoted strings can contain either.
function lenient(text) {
    return JSON.parse(text.replace(/^\ufeff/, "")
        .replace(new RegExp("(" + STRING + ")|//[^\\r\\n]*|/\\*[\\s\\S]*?\\*/", "g"), (_, quoted) => quoted ?? " ")
        .replace(new RegExp("(" + STRING + ")|,(?=\\s*[\\]}])", "g"), (_, quoted) => quoted ?? ""))
}
function fileUrl(path) {
    return "file:///" + path.replace(/\\/g, "/").replace(/^\/+/, "").split("/")
        .map((part, i) => i === 0 && /^[A-Za-z]:$/.test(part) ? part : encodeURIComponent(part)).join("/")
}
function profileIcon(value, folder) {
    if (typeof value !== "string" || !value.trim() || value.includes("%")) return {}
    value = value.trim()
    if (/^[A-Za-z]:[\\/]/.test(value)) return { icon: fileUrl(value) }
    if (/^file:/i.test(value)) return { icon: value }
    const data = value.match(/^ms-appdata:\/\/\/(local|roaming)\/(.+)$/i)
    if (data) return { icon: fileUrl((data[1].toLowerCase() === "local" ? folder : folder.replace(/LocalState$/, "RoamingState")) + "/" + data[2]) }
    // Other addresses name pictures inside Terminal's own package
    if (/^[a-z-]+:/i.test(value)) return {}
    if (/\.\w+$/.test(value)) return { icon: fileUrl(folder + "/" + value) }
    return /[^\u0000-\u203b]/.test(value) ? { iconText: value } : {}
}
function profiles(id, terminal) {
    if (!terminal) return []
    try {
        const section = lenient(terminal.settings).profiles
        return section.list.filter(profile => profile?.guid && !profile.hidden).slice(0, 20).map(profile =>
            Object.assign(item("profile", String(profile.name ?? ""), id, "-p " + profile.guid),
                profileIcon(profile.icon ?? section.defaults?.icon, terminal.folder)))
    } catch (error) {
        console.warn("Could not read Windows Terminal's profiles:", error)
        return []
    }
}

// What an app's menu offers beside itself, as Windows' jump lists do
function jumpList(id, state) {
    const check = id.toLowerCase()
    const has = (...names) => names.some(name => check.includes(name))
    if (has(RECYCLE_BIN.toLowerCase(), "recyclebinfolder"))
        return [{ kind: "recycleBin", items: state.bin?.count ?? 0, bytes: state.bin?.bytes ?? 0 }]
    if (has("explorer.exe") || check.startsWith("explorer:"))
        return (state.quickFolders?.folders ?? []).map(folder =>
            Object.assign(item("folder", folder.name, "explorer:" + folder.path), { icon: folder.icon }))
            .concat(Object.assign(item("explorer", "File Explorer", THIS_PC), { icon: state.quickFolders?.icon ?? "" }))
    if (has("msedge", "chrome")) {
        const chrome = has("chrome")
        return [item("window", "New window", id),
            item("private", chrome ? "New Incognito window" : "New InPrivate window", id, chrome ? "--incognito" : "--inprivate")]
    }
    if (has("firefox.exe", "308046b0af4a39cb", "zen.exe", "f0dc299d809b9700"))
        // Store installs open a private window from an app id of its own
        return id.startsWith("aumid:")
            ? [item("window", "New window", id), item("private", "New private window", id + ";PrivateBrowsingAUMID")]
            : [item("window", "New window", id, "-new-window"), item("private", "New private window", id, "-private-window")]
    if (has("code.exe", "code - insiders.exe")) return [item("window", "New window", id, "-n")]
    if (has("windowsterminal")) return profiles(id, state.terminals?.[id])
    return []
}
