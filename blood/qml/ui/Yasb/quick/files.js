.pragma library
.import "shared.js" as S
.import "../taskbar.js" as Taskbar
// What is kept in files: files themselves, bookmarks, VS Code's recents, snippets, SSH hosts and the clipboard.

const KINDS = {
    text: "txt log md rtf doc docx odt tex epub", pdf: "pdf", image: "png jpg jpeg gif bmp svg webp ico tiff tif heic avif raw",
    video: "mp4 mkv avi mov wmv flv webm m4v mpg mpeg 3gp", audio: "mp3 wav flac aac ogg wma m4a opus mid midi",
    code: "py js ts jsx tsx c cpp h cs java go rs rb php html css scss json xml yaml yml toml ini cfg sh bat ps1",
    archive: "zip rar 7z tar gz bz2 xz zst cab", spreadsheet: "xls xlsx csv ods", presentation: "ppt pptx odp",
    database: "db sqlite mdb accdb sql", font: "ttf otf woff woff2", exe: "exe msi dll sys", disc: "iso img vhd vhdx"
}
const EDITED = {
    text: "txt log md rtf csv ini cfg yaml yml toml json xml env", image: "png jpg jpeg gif bmp svg webp ico",
    code: "py pyw js mjs cjs ts tsx jsx c cpp cc cxx h hpp cs java class go rs rb php html htm css scss sass less sh bash zsh bat cmd ps1 psm1 psd1 sql vue svelte dart swift kt kts"
}
const nameOf = path => path.split(/[\\/]/).pop()
function iconOf(name, folder, kinds) {
    if (folder) return "folder"
    const ending = name.includes(".") ? name.split(".").pop().toLowerCase() : ""
    return Object.keys(kinds).find(kind => ending && kinds[kind].split(" ").includes(ending)) ?? "file"
}

function files(host, config) {
    const icon = "search", backend = ["auto", "disk", "index", "everything"].includes(config.backend) ? config.backend : "auto"
    let asked = null, found = null
    function look(query) {
        asked = query
        host.ask("files", [backend, config.most, query], rows => {
            if (asked !== query) return
            found = { query, at: Date.now(), rows }
            host.refresh()
        })
    }
    // Everything's window takes a moment to start
    function start(exe) {
        host.open(exe, "-startup")
        for (const wait of [1500, 4000]) host.later(wait, () => { asked = found = null; host.refresh() })
    }
    function away(exe) {
        return [exe ? { title: "Everything is not running", description: "Click to launch Everything", icon: "warning", run() { start(exe) } }
            : { title: "Everything is not installed", description: "Click to download from voidtools.com", icon: "warning",
                run() { host.open("https://www.voidtools.com/"); return true } }]
    }
    function row([path, folder, bytes, created, modified]) {
        const name = nameOf(path) || path, isFolder = folder === "1", image = iconOf(name, isFolder, KINDS), size = isFolder ? "" : S.size(Number(bytes))
        const parent = path.slice(0, -name.length).replace(/\\$/, ""), home = host.home
        const near = home && (parent + "\\").toLowerCase().startsWith(home.toLowerCase() + "\\") ? "~" + parent.slice(home.length) : parent
        const day = ms => S.time("%Y-%m-%d %H:%M", new Date(Number(ms)))
        const metadata = [["File Size", size], ["Created", Number(created) ? day(created) : ""], ["Last Modified", Number(modified) ? day(modified) : ""]].filter(pair => pair[1])
        return { title: name, description: config.show_path === false ? "" : [size, near].filter(x => x).join(" - "), icon: image, path,
            run() { host.open(path); return true }, preview: { kind: "text", icon: image, title: name, subtitle: path, metadata },
            menu: [{ label: "Reveal in Explorer", run() { host.open("explorer.exe", `/select,"${path}"`); return true } }, { label: "Copy path", run() { host.copy(path) } }]
                .concat(isFolder ? [] : { label: "Copy file", run() { host.ask("copy-file", [path]) } }) }
    }
    return {
        name: "File Search", placeholder: "Search files and folders...", icon, match: text => text !== "",
        results(query) {
            if (!query) return [{ title: "Search files and folders", icon,
                description: "Backend: " + { auto: "Everything, else Windows Search", disk: "Disk Search", index: "Windows Search", everything: "Everything" }[backend] }]
            if (found?.query === query && Date.now() - found.at < 30000) {
                const [used, exe] = found.rows[0] ?? ["", ""]
                return used ? found.rows.slice(1).map(row) : backend === "everything" ? away(exe)
                    : [{ title: "No search backend available", description: "Install Everything or enable Windows Search indexer", icon }]
            }
            if (asked !== query || found?.query === query) look(query)
            return null
        },
        closed() {
            if (asked !== null && found?.query !== asked) host.ask("files-stop", [""])
            asked = found = null
        }
    }
}

const CHROMIUM = { chrome: "Google\\Chrome\\User Data", edge: "Microsoft\\Edge\\User Data", brave: "BraveSoftware\\Brave-Browser\\User Data",
    vivaldi: "Vivaldi\\Application\\User Data", chromium: "Chromium\\User Data" }
const FIREFOX = { firefox: "Mozilla\\Firefox\\Profiles", zen: "zen\\Profiles" }
function chromium(text) {
    const out = []
    const walk = (node, folder) => {
        if (node?.type === "url") out.push({ title: node.name, url: node.url ?? "", folder })
        else if (node?.type === "folder") for (const child of node.children ?? []) walk(child, folder ? folder + "/" + node.name : node.name)
    }
    const roots = S.parse(text)?.roots
    for (const root of ["bookmark_bar", "other", "synced"]) walk(roots?.[root], "")
    return out
}
function bookmarks(host, config) {
    const icon = "bookmark", only = config.browser ?? "all"
    const wanted = list => Object.keys(list).filter(name => only === "all" || only === name)
    function load(done) {
        const all = []
        let left = 1
        const end = () => { if (!--left) done(all) }
        const add = (browser, list) => all.push(...list.map(mark => Object.assign(mark, { browser })))
        for (const browser of wanted(CHROMIUM)) {
            left++
            const profile = only === "all" ? "Default" : config.profile ?? "Default"
            host.ask("read", [`%LOCALAPPDATA%\\${CHROMIUM[browser]}\\${profile}\\Bookmarks`], rows => { if (rows.length) add(browser, chromium(rows[0][0])); end() })
        }
        for (const browser of wanted(FIREFOX)) {
            const root = "%APPDATA%\\" + FIREFOX[browser]
            left++
            host.ask("list", [root], rows => {
                for (const [profile, folder] of rows) if (folder === "1") {
                    left++
                    host.ask("sqlite", [`${root}\\${profile}\\places.sqlite`, "SELECT b.title, p.url FROM moz_bookmarks b JOIN moz_places p ON b.fk = p.id WHERE b.type = 1 AND p.url NOT LIKE 'place:%'"],
                        rows => { add(browser, rows.map(([title, url]) => ({ title, url, folder: "" }))); end() })
                }
                end()
            })
        }
        end()
    }
    return {
        name: "Browser Bookmarks", placeholder: "Search bookmarks...", icon, match: () => true,
        results(query) {
            const all = host.cached("bookmarks", 60000, load)
            if (!all) return null
            if (!all.length) return [{ title: "No bookmarks found", description: "Check browser setting in Quick Launch config", icon }]
            const q = query.toLowerCase(), some = q ? all.filter(mark => [mark.title, mark.url, mark.folder].some(text => (text ?? "").toLowerCase().includes(q))) : all.slice(0, 50)
            if (!some.length) return [{ title: "No bookmarks matching " + query, description: "Try a different search", icon }]
            return some.map(mark => ({ title: mark.title || mark.url, icon, run() { host.open(mark.url); return true },
                description: [mark.browser[0].toUpperCase() + mark.browser.slice(1), mark.folder, mark.url].filter(x => x).join("  •  ") }))
        }
    }
}

function vscode(host, config) {
    const root = "%LOCALAPPDATA%\\Programs\\Microsoft VS Code"
    const SQL = "SELECT value FROM ItemTable WHERE key = 'history.recentlyOpenedPathsList'"
    // Newer versions share their state between editions, in a folder that product.json names
    function places(done) {
        const usual = "%APPDATA%\\Code\\User\\globalStorage\\state.vscdb"
        if (config.state_storage_path) return done([config.state_storage_path])
        host.ask("list", [root], rows => {
            const next = folders => {
                if (!folders.length) return done([usual])
                host.ask("read", [`${root}\\${folders[0][0]}\\resources\\app\\product.json`], rows => {
                    if (!rows.length) return next(folders.slice(1))
                    const shared = S.parse(rows[0][0])?.sharedDataFolderName
                    done(shared ? [`%USERPROFILE%\\${shared}\\sharedStorage\\state.vscdb`, usual] : [usual])
                })
            }
            next(S.sorted(rows.filter(row => row[1] === "1"), (a, b) => b[2] - a[2]))
        })
    }
    function load(done) {
        places(paths => {
            const next = () => host.ask("sqlite", [paths.shift(), SQL], rows => {
                if (!rows.length && paths.length) return next()
                done(S.parse(rows[0]?.[0] ?? "")?.entries ?? [])
            })
            next()
        })
    }
    function item(entry) {
        const uri = entry.fileUri ?? entry.folderUri ?? entry.workspace?.configPath
        if (typeof uri !== "string") return null
        let path = uri
        try { path = decodeURIComponent(uri) } catch (e) {}
        path = path.replace(/^file:\/\/\//, "").replace(/^vscode-remote:\/\//, "").replace(/^[a-z]:.*/i, all => all.replace(/\//g, "\\"))
        return { uri, folder: !entry.fileUri, path, name: entry.label || nameOf(path) }
    }
    function score(query, one) {
        const tight = query.replace(/ /g, ""), within = word => (one.name + "\n" + one.path).toLowerCase().includes(word)
        const best = Math.max(S.fuzzy(query, one.name) ?? 0, S.fuzzy(query, one.path) ?? 0, (S.fuzzy(tight, one.name) ?? 0) - 0.5, (S.fuzzy(tight, one.path) ?? 0) - 0.5)
        return best > 0 ? best : query.split(/\s+/).every(within) ? 1 : 0
    }
    const row = one => ({ title: one.name, description: one.path, icon: iconOf(one.name, one.folder, EDITED), run() {
        // An address with a quote in it could add an argument
        if (!/["\s]/.test(one.uri)) host.open("code", `${one.folder ? "--folder-uri" : "--file-uri"} "${one.uri}"`, "", true)
        return true
    } })
    return {
        name: "VSCode", placeholder: "Search VSCode recents...", icon: "vscode", match: () => true,
        results(query) {
            const entries = host.cached("vscode", 15000, load)
            if (!entries) return null
            const all = entries.map(item).filter(one => one), q = query.toLowerCase()
            if (q) return S.sorted(all.map(one => [score(q, one), one]).filter(pair => pair[0]), (a, b) => b[0] - a[0]).map(pair => row(pair[1]))
            const group = (title, some) => some.length ? [{ title, separator: true }].concat(some.map(row)) : []
            return group("Folders & Workspaces", all.filter(one => one.folder)).concat(group("Files", all.filter(one => !one.folder)))
        }
    }
}

function snippets(host, config) {
    const icon = "snippet"
    let editing = ""
    const all = () => Array.from(host.kept("snippets") ?? []).filter(one => one?.content)
    const keep = list => host.keep("snippets", list)
    const form = (title, content) => ({ kind: "edit", action: "save_snippet", fields: [
        { id: "title", type: "text", label: "Title", placeholder: "Snippet name", value: title },
        { id: "content", type: "multiline", label: "Content", placeholder: "Snippet text that will be typed...", value: content }] })
    function filled(text) {
        const now = new Date(), formats = { date: "%Y-%m-%d", time: "%H:%M:%S", datetime: "%Y-%m-%d %H:%M:%S" }
        return text.replace(/\{\{(\w+)(?::([^}]+))?\}\}/g, (whole, name, format) => {
            name = name.toLowerCase()
            return formats[name] ? S.time(format ?? formats[name], now) : name === "clipboard" ? host.clipboard() : name === "username" ? host.user() : whole
        })
    }
    function save(id, values) {
        const title = values.title?.trim() || "Untitled", content = values.content, now = Date.now() / 1000
        editing = ""
        if (!content) return
        keep(id ? all().map(one => one.id === id ? Object.assign({}, one, { title, content }) : one)
            : all().concat({ id: `${Date.now().toString(16)}-${Math.random().toString(16).slice(2)}`, title, content, created: now, last_used: now, use_count: 0 }))
    }
    const edited = id => (action, values) => { if (action === "save_snippet") save(id, values); else editing = ""; return false }
    function row(one) {
        const open = editing === one.id, first = one.content.split("\n")[0]
        return { title: one.title || "Untitled", description: open ? "Editing..." : first.length > 80 ? first.slice(0, 80) + "..." : first, icon,
            preview: open ? form(one.title, one.content) : { kind: "text", title: one.title, text: one.content }, edited: edited(one.id),
            run() {
                if (open) return undefined
                host.ask("type", [config.type_delay ?? 200, filled(one.content)])
                keep(all().map(other => other.id === one.id ? Object.assign({}, other, { last_used: Date.now() / 1000, use_count: (other.use_count ?? 0) + 1 }) : other))
                return true
            },
            menu: [{ label: "Copy to clipboard", run() { host.copy(filled(one.content)) } }, { label: "Edit snippet", run() { editing = one.id; return false } },
                { label: "Delete snippet", separated: true, run() { keep(all().filter(other => other.id !== one.id)); return false } }] }
    }
    return {
        name: "Snippets", placeholder: "Search snippets...", icon, match: () => false,
        results(query) {
            const q = query.toLowerCase(), list = S.sorted(all(), (a, b) => (b.last_used ?? 0) - (a.last_used ?? 0))
            if (q) return list.filter(one => ((one.title ?? "") + "\n" + one.content).toLowerCase().includes(q)).map(row)
            return list.map(row).concat({ title: "Create new snippet", description: "Add a new text snippet", icon, preview: form("", ""), edited: edited("") })
        },
        cancel() { editing = "" }, closed() { editing = "" }
    }
}

const SSH = [["hostname", "HostName"], ["user", "User"], ["port", "Port"], ["identityfile", "IdentityFile"]]
function hosts(text) {
    const out = []
    let now = null
    for (const line of text.split(/\r?\n/)) {
        const typed = /^\s*(\w+)\s+(.+?)\s*$/.exec(line)
        if (!typed) continue
        const key = typed[1].toLowerCase(), value = typed[2].replace(/^"+|"+$/g, "")
        if (key === "host") { now = value.includes("*") ? null : { host: value }; if (now) out.push(now) }
        else if (now && SSH.some(pair => pair[0] === key)) now[key] = value
    }
    return out
}
const block = entry => [`Host ${entry.host}`].concat(SSH.filter(([key]) => entry[key]).map(([key, name]) => `    ${name} ${entry[key]}`)).join("\n") + "\n"
// The file with one host changed, or added when there was none. The rest stays as it is.
function rewritten(text, old, entry) {
    if (!old) return text + (!text || text.endsWith("\n\n") ? "" : text.endsWith("\n") ? "\n" : "\n\n") + block(entry) + "\n"
    const out = []
    let inside = false
    for (const line of text.match(/[^\n]*\n|[^\n]+$/g) ?? []) {
        const typed = /^\s*host\s+(\S.*?)\s*$/i.exec(line)
        if (typed) {
            inside = typed[1].replace(/^"+|"+$/g, "") === old
            if (inside) out.push(block(entry) + "\n")
        }
        if (!inside) out.push(line)
    }
    return out.join("")
}
function command(entry) {
    const to = entry.hostname || entry.host
    return ["ssh"].concat(entry.port ? ["-p", entry.port] : [], entry.identityfile ? ["-i", `"${entry.identityfile}"`] : [], entry.user ? `${entry.user}@${to}` : to).join(" ")
}
function ssh(host, config) {
    const icon = "ssh", path = config.ssh_config_path || "%USERPROFILE%\\.ssh\\config"
    let editing = ""
    const read = done => host.ask("read", [path], rows => done(rows[0]?.[0] ?? ""))
    const form = (entry = {}) => ({ kind: "edit", action: "save_ssh_connection", fields: [["host", "Host alias", "e.g. myserver"], ["hostname", "Hostname / IP", "e.g. 192.168.1.10"],
        ["user", "User", "e.g. root"], ["port", "Port", "22"], ["identityfile", "Identity file", "e.g. ~/.ssh/id_rsa  (leave blank for default)"]]
        .map(([id, label, placeholder]) => ({ id, type: "text", label, placeholder, value: entry[id] ?? "" })) })
    const edited = old => (action, values) => {
        editing = ""
        const entry = {}
        for (const id in values) entry[id] = values[id].replace(/[\r\n]/g, "").trim()
        if (action === "save_ssh_connection" && entry.host && !entry.host.includes("*"))
            read(text => host.ask("write", [path, rewritten(text, old, entry)], () => { host.forget("ssh"); host.refresh() }))
        return false
    }
    function connect(entry, verb) {
        const line = command(entry)
        host.open("wt", `new-tab --title "SSH: ${entry.host.replace(/"/g, "")}" -- ${line}`, verb, false, ok => { if (!ok) host.open("cmd.exe", "/k " + line, verb) })
        return true
    }
    const fresh = () => ({ title: "Add new connection", description: "Create a new SSH host entry", icon, preview: form(), edited: edited("") })
    return {
        name: "SSH", placeholder: "Search SSH hosts...", icon, match: () => true,
        results(query) {
            const text = host.cached("ssh", 60000, read)
            if (text === undefined) return null
            const all = hosts(text), q = query.toLowerCase()
            if (!all.length) return [{ title: "No SSH hosts found", description: "Add Host entries to ~/.ssh/config to see them here", icon }, fresh()]
            const some = all.filter(entry => [entry.host, entry.hostname, entry.user].some(text => (text ?? "").toLowerCase().includes(q)))
            if (!some.length) return [{ title: "No matching SSH hosts", description: "Try a different search term", icon }]
            return some.map(entry => ({ title: entry.host, icon, run: () => connect(entry), edited: edited(entry.host), preview: editing === entry.host ? form(entry) : null,
                description: [entry.hostname !== entry.host && entry.hostname, entry.user && "user: " + entry.user, entry.port && "port: " + entry.port].filter(x => x).join(" · ") || command(entry),
                menu: [{ label: "Open", run: () => connect(entry) }, { label: "Open as Administrator", run: () => connect(entry, "runas") },
                    { label: "Copy SSH Command", run() { host.copy(command(entry)) } }, { label: "Edit connection", separated: true, run() { editing = entry.host; return false } }]
            })).concat(q ? [] : fresh())
        },
        cancel() { editing = "" }, closed() { editing = ""; host.forget("ssh") }
    }
}

function clipboard(host, config) {
    const icon = "clipboard"
    const act = (what, id) => host.ask("clipboard", [what, id], () => { host.forget("clipboard"); host.refresh() })
    const clear = { title: "Clear clipboard history", description: "Delete all saved history items", icon: "clear", run() { act("clear", "") } }
    const PROBLEMS = { disabled: ["Clipboard history is disabled", "Open Settings > System > Clipboard to enable"], denied: ["Clipboard access denied", "Try again while YASB is focused"] }
    function row([id, ms, formats, kind, text, width, height, bytes]) {
        const at = new Date(Number(ms)), when = S.time("%I:%M %p", at), full = S.time("%Y-%m-%d %H:%M:%S", at)
        const use = () => { act("use", id); return true }
        const out = { title: "Clipboard item", description: "Unsupported format · " + when, icon, run: use, menu: [{ label: "Copy to clipboard", run: use },
            { label: "Delete from history", separated: true, run() { act("delete", id) } }] }
        if (kind === "text") {
            const words = text.split(/\s+/).filter(x => x).length, line = text.replace(/\s+/g, " ").trim(), whole = text.trim()
            const label = formats.includes("HTML Format") ? "Rich Text" : "Plain Text"
            Object.assign(out, { icon: "text", title: line.length > 90 ? line.slice(0, 89) + "…" : line, description: `${label} - ${words} words · ${when}`,
                preview: { kind: "text", title: `${label} - ${words} words, ${text.length} chars, ${text.split("\n").length} lines`, subtitle: `${full}\nFormats: ${formats}`,
                    text: whole.length > 1500 ? whole.slice(0, 1499) + "..." : whole } })
        } else if (kind === "image") {
            const size = Number(width) ? `${width}x${height}` : "Unknown", weight = Number(bytes) ? " - " + S.size(Number(bytes)) : ""
            Object.assign(out, { icon: "image", title: "Image - " + size, description: `Bitmap${weight} · ${when}`,
                preview: { kind: "image", title: `Image - ${size}${weight}`, subtitle: `${full}\nDimension: ${size}\nFormats: ${formats}`, image_data: text } })
        }
        return out
    }
    return {
        name: "Clipboard History", placeholder: "Search clipboard history...", icon, match: () => true,
        results(query) {
            const q = query.toLowerCase()
            if (["clear", "clear all", "clear history"].includes(q)) return [clear]
            const rows = host.cached("clipboard", 3000, done => host.ask("clipboard", ["list", config.max_items ?? 30], done))
            if (!rows) return null
            const status = rows[0]?.[0]
            if (status !== "success") {
                const [title, description] = PROBLEMS[status] ?? ["Unable to read clipboard history", "Try again in a moment"]
                return [{ title, description, icon: "warning", run: status === "disabled" ? () => { host.open("ms-settings:clipboard"); return true } : null }]
            }
            if (rows.length < 2) return [{ title: "Clipboard history is empty", description: "Copy something to start", icon }]
            const some = rows.slice(1).map(row).filter(one => (one.title + " " + one.description).toLowerCase().includes(q))
            if (!some.length) return [{ title: "No clipboard matches", description: "Try a different search term", icon }]
            return q ? some : some.slice(0, config.most - 1).concat(clear)
        },
        closed() { host.forget("clipboard") }
    }
}

// Windows Terminal's installations, with the profiles of each
const TERMINALS = [["Windows Terminal", "WindowsTerminal", "windows-terminal"], ["Windows Terminal Preview", "WindowsTerminalPreview", "windows-terminal-preview"],
    ["Windows Terminal Canary", "WindowsTerminalCanary", "windows-terminal-canary"]]
function terminals(host) {
    const icon = "windows-terminal", apps = "%LOCALAPPDATA%\\Microsoft\\WindowsApps"
    function load(done) {
        const out = []
        let left = TERMINALS.length
        TERMINALS.forEach(([label, name, icon], i) => {
            const family = `Microsoft.${name}_8wekyb3d8bbwe`
            host.ask("read", [`%LOCALAPPDATA%\\Packages\\${family}\\LocalState\\settings.json`], rows => {
                let list = []
                try { list = Taskbar.lenient(rows[0]?.[0] ?? "{}").profiles?.list ?? [] } catch (e) { console.warn("Could not read the profiles of", label) }
                host.ask("list", [`${apps}\\${family}`], own => {
                    const exe = own.some(row => row[0].toLowerCase() === "wt.exe") ? `${apps}\\${family}\\wt.exe` : `${apps}\\wt.exe`
                    out[i] = { label, icon, exe, profiles: Array.from(list).filter(one => one?.name && one.guid && !one.hidden) }
                    if (!--left) done(out.filter(one => one.profiles.length))
                })
            })
        })
    }
    return {
        name: "Terminal", placeholder: "Search terminal profiles...", icon, match: () => true,
        results(query) {
            const all = host.cached("terminals", 600000, load), q = query.toLowerCase(), out = []
            if (!all) return null
            if (!all.length) return [{ title: "No Windows Terminal installation found", description: "Install Windows Terminal from the Microsoft Store", icon }]
            for (const one of all) {
                const some = one.profiles.filter(profile => [profile.name, profile.commandline, one.label].some(text => (text ?? "").toLowerCase().includes(q)))
                if (some.length && all.length > 1) out.push({ title: one.label, separator: true })
                for (const profile of some) {
                    const open = verb => () => { host.open(one.exe, `-p "${profile.guid}"`, verb); return true }
                    out.push({ title: profile.name, description: profile.commandline ?? "", icon: one.icon, run: open(), menu: [{ label: "Open", run: open() }, { label: "Open as Administrator", run: open("runas") }] })
                }
            }
            return out.length ? out : [{ title: "No matching profiles", description: "Try a different search term", icon }]
        },
        closed() { host.forget("terminals") }
    }
}
