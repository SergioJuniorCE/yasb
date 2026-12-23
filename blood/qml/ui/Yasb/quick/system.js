.pragma library
.import "shared.js" as S
.import "lists.js" as Lists
// What runs on this PC: apps, windows, processes, ports, WSL, the power commands and the pages of Settings.

// Names in Start that aren't apps
const SKIPPED = /readme|documentation|license|setup|administrative tools|\b(uninstall|installer|help)\b/i
const spaced = name => name.replace(/([a-z])(?=[A-Z])|([A-Z])(?=[A-Z][a-z])/g, "$1$2 ")
function apps(host, config) {
    const icon = "apps"
    let entries = null, from = null, panel = null
    function history() {
        const kept = host.kept("recent")
        if (!Array.isArray(kept)) return Object.assign({}, kept)
        // As YASB kept it once
        const out = {}
        for (const one of kept) if (one?.key) out[one.key] = { name: one.name, path: one.path, count: 1, last_used: one.timestamp ?? 0 }
        return out
    }
    // YASB 3 knew an app by its shortcut, so one of the same name counts too
    const keyOf = (all, app) => (app.key in all) ? app.key : Object.keys(all).find(key => all[key]?.name === app.name)
    function record(app) {
        const all = history(), key = keyOf(all, app), before = all[key]
        delete all[key]
        all[app.key] = { name: app.name, path: app.path, count: (before?.count ?? 0) + 1, last_used: Date.now() / 1000 }
        host.keep("recent", all)
    }
    function boost(entry) {
        if (!entry) return 0
        const hours = (Date.now() / 1000 - (entry.last_used ?? 0)) / 3600
        return Math.min((entry.count ?? 0) * (hours < 4 ? 1 : hours < 24 ? 0.8 : hours < 168 ? 0.6 : 0.4) * 1.5, 3)
    }
    function list() {
        const extra = host.cached("control-panel", 86400000, done => host.ask("control-panel", [""], done))
        if (entries && from === host.apps && panel === extra) return entries
        from = host.apps
        panel = extra
        const seen = new Set()
        const first = name => { const low = name.toLowerCase(), tight = low.replace(/ /g, ""); return !seen.has(low) && !seen.has(tight) && !!seen.add(low).add(tight) }
        const own = from.filter(app => !SKIPPED.test(app.name) && first(app.name))
            .map(app => ({ name: app.name, id: app.id, path: "UWP::" + app.id, picture: app.icon, target: app.kind === "desktop" && /:\\/.test(app.target) ? app.target : "", store: app.kind === "store" }))
        const items = (extra ?? []).filter(row => first(row[1])).map(([id, name, tip]) => ({ name, id, path: "CPL::" + id, panel: true, tip: tip || "Control Panel" }))
        return entries = own.concat(items).map(app => Object.assign(app, { key: `${app.name}::${app.path}` }))
    }
    function launch(app, verb) {
        record(app)
        if (app.panel) host.open("control.exe", "/name " + app.id, verb)
        else if (verb === "runasuser") host.open(app.target, "", verb)
        else host.open("shell:AppsFolder\\" + app.id, "", verb)
        return true
    }
    function menu(app, recent) {
        const out = [{ label: "Run as administrator", run: () => launch(app, "runas") }]
        if (app.target) out.push({ label: "Run as different user", run: () => launch(app, "runasuser") },
            { label: "Open file location", run() { host.open("explorer.exe", `/select,"${app.target}"`); return true } }, { label: "Copy path", run() { host.copy(app.target) } })
        else out.push({ label: app.panel ? "Copy canonical name" : "Copy App ID", run() { host.copy(app.id) } })
        if (recent) out.push({ label: "Remove from recent", separated: true, run() { const all = history(); delete all[recent]; host.keep("recent", all); return false } })
        if (!app.panel) out.push({ label: "Uninstall", separated: true, run() { host.open("ms-settings:appsfeatures"); return true } })
        return out
    }
    return {
        name: "Applications", placeholder: "Search applications...", icon, match: () => true,
        results(query) {
            const told = config.show_description ? host.cached("descriptions", 3600000, done => host.ask("describe", [""], rows => done(new Map(rows)))) : null
            const all = list(), before = history(), recent = config.show_recent !== false
            const usedOf = app => before[keyOf(before, app)]
            const byName = (a, b) => { const x = a.name.toLowerCase(), y = b.name.toLowerCase(); return x < y ? -1 : x > y ? 1 : 0 }
            let some
            if (!query) {
                const used = recent ? S.sorted(all.filter(usedOf), (a, b) => usedOf(b).last_used - usedOf(a).last_used).slice(0, config.max_recent ?? 10) : []
                some = used.concat(S.sorted(all.filter(app => !used.includes(app)), byName))
            } else {
                some = S.sorted(all.map(app => {
                    let score = S.fuzzy(query, app.name)
                    if (score === null && app.store) {
                        score = S.fuzzy(query, spaced(app.id.split("!")[0].split("_")[0].split(".").pop()))
                        if (score !== null) score = Math.min(score, 3.5)
                    }
                    return [score !== null && recent && score >= 3 ? score + boost(usedOf(app)) : score, app]
                }).filter(pair => pair[0] !== null), (a, b) => b[0] - a[0]).map(pair => pair[1])
            }
            return some.slice(0, config.most).map(app => ({ title: app.name, description: config.show_description ? app.tip ?? told?.get(app.id) ?? "" : "", icon: app.panel ? "settings" : icon,
                picture: app.picture, run: () => launch(app), menu: menu(app, keyOf(before, app)) }))
        }
    }
}

function windows(host) {
    return {
        name: "Window Switcher", placeholder: "Switch to window...", icon: "windows-switcher", match: () => true,
        results(query) {
            return host.windows.map((window, i) => {
                const title = window.title || "Unknown", name = window.process || "Unknown"
                const score = query ? Math.max(S.fuzzy(query, title) ?? -1, S.fuzzy(query, name) ?? -1) : 0
                return { score, i, row: { title, description: "Running - " + name.replace(/\.\w+$/, ""), icon: "windows-switcher", picture: window.icon,
                    run() { host.later(150, () => host.send("window-switch " + window.hwnd)); return true } } }
            }).filter(one => one.score >= 0).sort((a, b) => b.score - a.score || a.i - b.i).map(one => one.row)
        }
    }
}

const COMMANDS = [["shutdown, shut down, power off, turn off", "Shutdown", "Shut down the computer", "shutdown", "shutdown"], ["restart, reboot", "Restart", "Restart the computer", "restart", "restart"],
    ["sleep, stand by, standby", "Sleep", "Put the computer to sleep", "sleep", "sleep"], ["hibernate", "Hibernate", "Hibernate the computer", "hibernate", "hibernate"],
    ["lock, lock screen", "Lock", "Lock the workstation", "lock", "lock"],
    ["sign out, signout, log out, logout, log off, logoff", "Sign out", "Sign out of the current session", "sign-out", "signout"],
    ["force shutdown, force shut down", "Force Shutdown", "Force shutdown (skip app close prompts)", "shutdown", "force_shutdown"],
    ["force restart, force reboot", "Force Restart", "Force restart (skip app close prompts)", "restart", "force_restart"]]
const within = (query, words) => words.split(", ").some(word => word.includes(query))
function commands(host) {
    return {
        name: "System Commands", placeholder: "Search system commands...", icon: "system", match: text => text.length > 2 && COMMANDS.some(one => within(text.toLowerCase(), one[0])),
        results(query) {
            const q = query.toLowerCase()
            const score = words => words === q ? 100 : words.startsWith(q) ? 80 : words.includes(q) ? 60 : 0
            return S.sorted(COMMANDS.map(one => [Math.max(...one[0].split(", ").map(score)), one]).filter(pair => pair[0]), (a, b) => q ? b[0] - a[0] : 0)
                .map(([, [, title, description, icon, action]]) => ({ title, description, icon, run() { host.send("power " + action); return true } }))
        }
    }
}
function settings(host) {
    return {
        name: "Windows Settings", placeholder: "Search Windows settings...", icon: "settings", match: text => text.length > 1 && Lists.PAGES.some(page => within(text.toLowerCase(), page[0])),
        results(query) {
            const q = query.toLowerCase()
            return Lists.PAGES.filter(page => within(q, page[0]) || page[1].toLowerCase().includes(q))
                .map(([, title, description, icon, uri]) => ({ title, description, icon, run() { host.open(uri); return true } }))
        }
    }
}

// Windows needs these; quick.cpp refuses them too
const PROTECTED = ["system", "registry", "smss.exe", "csrss.exe", "wininit.exe", "services.exe", "lsass.exe", "winlogon.exe", "dwm.exe", "explorer.exe", "svchost.exe"]
function processes(host) {
    const icon = "kill-process"
    return {
        name: "Process Killer", placeholder: "Type a process name to kill...", icon, match: text => /^kill\s+\S/i.test(text),
        results(query, alone) {
            const q = (alone ? query : query.replace(/^kill\s+/i, "")).toLowerCase()
            if (!q) return [{ title: "Type a process name to kill", description: "e.g. notepad, chrome, firefox", icon }]
            const rows = host.cached("processes", 2000, done => host.ask("processes", [""], done))
            if (!rows) return null
            const groups = {}
            for (const [pid, exe, bytes] of rows) {
                const key = exe.toLowerCase()
                if (PROTECTED.includes(key) || !key.includes(q)) continue
                groups[key] = groups[key] ?? { exe, pids: [], bytes: 0 }
                groups[key].pids.push(pid)
                groups[key].bytes += Number(bytes)
            }
            return Object.values(groups).sort((a, b) => b.bytes - a.bytes).map(({ exe, pids, bytes }) => ({ title: "Kill " + exe, icon,
                description: `${pids.length} process${pids.length > 1 ? "es" : ""}, ${(bytes / 1048576).toFixed(1)} MB`,
                run() { kill(host, pids.reduce((all, pid) => all.concat(pid, exe), []), true) } }))
        }
    }
}
function kill(host, args, close) {
    host.ask("kill", args, rows => {
        host.forget("processes")
        host.forget("ports")
        if (close && Number(rows[0]?.[0])) host.close()
        else host.refresh()
    })
}

function ports(host, config) {
    const icon = "port", help = "80, tcp 443, chrome, kill 80"
    return {
        name: "Port Viewer", placeholder: "Search open ports...", icon, match: () => true,
        results(query) {
            if (!query) return [{ title: "Port Viewer", description: "e.g. " + help, icon }]
            const words = query.toLowerCase().split(/\s+/)
            const ending = ["kill", "k"].includes(words[0]) && !!words.shift(), proto = ["tcp", "udp", "all"].includes(words[0]) ? words.shift() : "all"
            const number = /^\d+$/.test(words[0] ?? "") ? words.shift() : "", name = words.join(" ")
            const rows = host.cached("ports", 2000, done => host.ask("ports", [""], done))
            if (!rows) return null
            if (!rows.length) return [{ title: "No ports found", description: "Windows listed no ports", icon }]
            const listening = !config.include_established && !name && !ending
            const out = rows.filter(([kind, local, port, foreign, far, state, pid, exe]) => {
                if (proto !== "all" && kind.toLowerCase() !== proto) return false
                if (kind.toLowerCase() === "tcp" && listening && state.toUpperCase() !== "LISTENING") return false
                // To end one, its port in full or a process ID too high for a port
                if (number && ending && !(Number(number) > 65535 ? pid === number : port === number || (kind.toLowerCase() === "tcp" && far === number))) return false
                if (number && !ending && !port.includes(number)) return false
                return !name || `${exe || "PID " + pid} ${local} ${foreign} ${kind} ${state}`.toLowerCase().includes(name)
            }).slice(0, config.most).map(([kind, local, , foreign, , state, pid, exe]) => {
                const type = kind.toUpperCase()
                if (ending) return { title: "Kill " + (exe || "PID " + pid), description: [type, local, state, "PID " + pid].filter(x => x).join(", "), icon, run() { kill(host, [pid, exe], false) } }
                return { title: `${type} ${local}${exe ? `  (${exe})` : ""}`, icon, run() { host.copy(`${type} ${local} ${state} PID ${pid} ${exe}`.replace(/\s+/g, " ").trim()) },
                    description: [state, "PID " + pid, foreign && foreign !== "*:*" && "-> " + foreign].filter(x => x).join(", ") }
            })
            return out.length ? out : [{ title: "No matching ports", description: "Try: " + help, icon }]
        }
    }
}

const columns = line => line.trim().split(/\s{2,}/)
function installed(text) {
    return text.replace(/\0/g, "").split(/\r?\n/).filter(line => line.trim()).slice(1).map(line => {
        const [name, state, version] = columns(line)
        return { name: name.replace(/^\*\s*/, ""), first: name.startsWith("*"), state: state ?? "Unknown", version: version ?? "" }
    })
}
// The rows under the header, whose words are never translated
function online(text) {
    const lines = text.replace(/\0/g, "").split(/\r?\n/)
    const at = lines.findIndex(line => /^\s*NAME\s+FRIENDLY NAME/i.test(line))
    return at < 0 ? [] : lines.slice(at + 1).filter(line => line.trim()).map(columns).map(([name, friendly]) => ({ name, friendly: friendly ?? name }))
}
function wsl(host, config) {
    const icon = "wsl", busy = new Set()
    const run = (line, wait, done) => host.ask("run", ["wsl.exe " + line, wait], rows => done(Number(rows[0]?.[0] ?? -1), rows[0]?.[1] ?? ""))
    const quoted = name => `"${name.replace(/"/g, "")}"`
    function load(done) {
        run("--status", 5000, code => {
            if (code === 50 || code === -1) return done({ missing: true })
            run("--list --verbose", 8000, (code, text) => {
                const have = code === 0 ? installed(text) : []
                if (config.show_online === false) return done({ have, more: [] })
                run("--list --online", 15000, (code, text) => done({ have, more: online(text).filter(one => !have.some(other => other.name.toLowerCase() === one.name.toLowerCase())) }))
            })
        })
    }
    const terminal = (exe, args) => { host.open("wt.exe", `${exe} ${args}`, "", false, ok => { if (!ok) host.open(exe, args) }); return true }
    function turn(one, on) {
        busy.add(one.name)
        run(on ? `-d ${quoted(one.name)} -e sh -c "nohup sleep infinity > /dev/null 2>&1 &"` : "--terminate " + quoted(one.name), 15000, code => {
            busy.delete(one.name)
            if (code === 0) one.state = on ? "Running" : "Stopped"
            host.refresh()
        })
        return false
    }
    const again = line => () => { run(line, 60000, () => { host.forget("wsl"); host.refresh() }); return undefined }
    function row(one) {
        const on = one.state.toLowerCase() === "running", shell = { label: "Open shell", run: () => terminal("wsl.exe", "-d " + quoted(one.name)) }
        return { title: one.name, icon: on ? "wsl-running" : "wsl-stopped", loading: busy.has(one.name), run: () => busy.has(one.name) ? undefined : turn(one, !on),
            description: [one.state, one.version && "WSL" + one.version, one.first && "Default", "Enter to " + (on ? "Stop" : "Start")].filter(x => x).join(" · "),
            menu: (on ? [shell, { label: "Stop", separated: true, run: () => turn(one, false) }] : [{ label: "Start", run: () => turn(one, true) }, shell])
                .concat(one.first ? [] : { label: "Set as default", separated: true, run: again("--set-default " + quoted(one.name)) },
                    { label: "Unregister (remove) distribution", separated: true, run: again("--unregister " + quoted(one.name)) }) }
    }
    return {
        name: "WSL", placeholder: "Search WSL distributions...", icon, match: () => true,
        results(query) {
            const all = host.cached("wsl", 600000, load), q = query.toLowerCase()
            if (!all) return [{ title: "Loading WSL distributions...", description: "Please wait", icon, loading: true }]
            if (all.missing) return [{ title: "WSL is not installed", description: "Press Enter to run: wsl --install", icon: "warning", run: () => terminal("cmd.exe", "/k wsl --install") }]
            const have = all.have.filter(one => one.name.toLowerCase().includes(q)), more = all.more.filter(one => (one.name + "\n" + one.friendly).toLowerCase().includes(q)), out = []
            if (have.length) out.push({ title: "Installed Distributions", separator: true }, ...have.map(row))
            if (!all.have.length && !q) out.push({ title: "No distributions installed", description: "Install one from the list below", icon })
            if (more.length) out.push({ title: "Available Online", separator: true }, ...more.map(one => ({ title: one.name, description: one.friendly, icon: "wsl-online",
                run: () => terminal("cmd.exe", "/k wsl.exe --install -d " + quoted(one.name)) })))
            return out.length ? out : [{ title: "No WSL distributions found", description: "Try a different search term", icon }]
        },
        closed() { if (!busy.size) host.forget("wsl") }
    }
}
