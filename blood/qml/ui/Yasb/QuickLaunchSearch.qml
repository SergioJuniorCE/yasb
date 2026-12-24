import QtQuick
import QtCore
import "quick/shared.js" as Shared
import "quick/figures.js" as Figures
import "quick/color.js" as Colors
import "quick/tools.js" as Tools
import "quick/files.js" as Files
import "quick/system.js" as System
import "quick/web.js" as Net

// Searches with every provider that is on, and runs what the user picks
QtObject {
    id: root
    property var providers: ({})
    property int maxResults: 50
    property bool homePage: false
    readonly property ListModel results: ListModel {
        // ListModel's own modelReset can't be told from here
        signal replaced()
    }
    property var rows: []
    property bool loading: false
    property string prediction: ""
    property var prefixes: []
    signal closeRequested()
    signal queryRequested(string text)
    signal colorPickRequested(string prefix)

    property var active: []
    property string query: ""
    property bool open: false
    readonly property var makers: ({
        apps: System.apps, bookmarks: Files.bookmarks, calculator: Figures.calculator, clipboard_history: Files.clipboard, color: Colors.color, binance: Figures.binance,
        currency: Figures.currency, dev_tools: Tools.developer, emoji: Tools.emoji, file_search: Files.files, hacker_news: Net.news, ip_info: Tools.network,
        kill_process: System.processes, port_viewer: System.ports, settings: System.settings, snippets: Files.snippets, ssh: Files.ssh, system_commands: System.commands,
        unit_converter: Figures.units, web_search: Net.search, window_switcher: System.windows, windows_terminal: Files.terminals, world_clock: Tools.clock,
        vscode: Files.vscode, github_notifications: Net.github, wsl: System.wsl
    })
    onProvidersChanged: configure()
    onMaxResultsChanged: configure()

    function configure() {
        const next = []
        for (const id in makers) {
            const config = Object.assign({}, providers[id], { most: Math.max(1, Math.min(500, maxResults)) })
            if (!providers[id] || config.enabled === false) continue
            const provider = makers[id](host, config)
            next.push(Object.assign(provider, { id, prefix: config.prefix === "*" ? "" : config.prefix ?? "", priority: config.priority ?? 0, shown: config.show_preview !== false }))
        }
        active = Shared.sorted(next, (a, b) => a.priority - b.priority)
        prefixes = active.filter(p => p.prefix).map(p => ({ prefix: p.prefix, name: p.name, placeholder: p.placeholder }))
        refresh()
    }

    // What the providers may use
    readonly property QtObject host: QtObject {
        id: host
        property var held: ({})
        property var still: ({})
        property var typed: null
        property string env: "?"
        property var hub: null
        readonly property string home: StandardPaths.writableLocation(StandardPaths.HomeLocation).toString().replace(/^file:\/\/\/?/, "").replace(/\//g, "\\")
        readonly property var apps: Array.from(Blood.state.startApps ?? [], app => ({ id: app.id, name: app.name, kind: app.kind, target: app.target, icon: Shared.url(app.icon) }))
        readonly property var windows: Array.from(Blood.state.windows ?? [])
        onAppsChanged: refresh()

        // A quarter of a megabyte of script, so it waits for the first search
        property var emojis: null
        function emoji() {
            if (!emojis) emojis = Qt.createComponent(Qt.resolvedUrl("quick/Emoji.qml")).createObject(root)
            return emojis?.all ?? []
        }
        function ask(what, args, done) { return QuickAnswers.ask(what, args, done) }
        function send(message) { if (!Blood.state.testing) Blood.send(message) }
        function refresh() { again.restart() }
        function close() { root.closeRequested() }
        function kept(name) { return QuickAnswers.kept[name] ?? null }
        function keep(name, value) { QuickAnswers.keep(name, value) }
        function get(url, done) { if (!Blood.state.testing) Web.request("GET", url, {}, undefined, 15000, done) }
        function later(wait, run) {
            const timer = delay.createObject(root, { interval: wait })
            timer.triggered.connect(() => { timer.destroy(); run() })
        }
        // What start(done) gave less than `lasts` ago. Older is given too while a new one comes, and undefined when there is none.
        function cached(key, lasts, start) {
            const one = held[key] ?? (held[key] = { at: 0, busy: false })
            if (!one.busy && Date.now() - one.at > lasts) {
                one.busy = true
                start(value => {
                    one.value = value
                    one.at = Date.now()
                    one.busy = false
                    // Unless it was forgotten meanwhile
                    if (held[key] === one) refresh()
                })
            }
            return one.value
        }
        function forget(key) { delete held[key] }
        // Whether the user has stopped typing this
        function settled(key, value) {
            const one = still[key]
            if (one?.value === value) return Date.now() - one.at >= 300
            still[key] = { value, at: Date.now() }
            later(320, () => { if (still[key]?.value === value) refresh() })
            return false
        }
        function open(file, args, verb, hidden, done) {
            ask("open", [verb ?? "", file, args ?? "", hidden ? "1" : ""], rows => { if (done) done(rows[0]?.[0] === "1") })
        }
        function copy(text) { pad.text = text; pad.selectAll(); pad.copy(); pad.text = "" }
        function clipboard() { pad.text = ""; pad.paste(); const text = pad.text; pad.text = ""; return text }
        function user() { return Blood.state.user?.name || cached("user", 86400000, done => ask("user", [""], rows => done(rows[0]?.[0] ?? ""))) || "" }
        function github() {
            if (hub) return hub
            const token = root.providers.github_notifications?.token ?? "env"
            if (token === "env") {
                const found = cached("github-env", 86400000, done => ask("run", ["cmd.exe /d /c echo %YASB_GITHUB_TOKEN%", 5000], rows => done((rows[0]?.[1] ?? "").trim())))
                if (found === undefined) return null
                hub = notifications.createObject(root, { token: found.includes("%") ? "" : found })
            } else hub = notifications.createObject(root, { token })
            return hub
        }
    }
    readonly property TextEdit pad: TextEdit { textFormat: TextEdit.PlainText; visible: false }
    readonly property Component delay: Component { Timer { running: true } }
    readonly property Timer again: Timer { interval: 0; onTriggered: root.refresh() }
    readonly property Component notifications: Component {
        GitHubNotifications {
            property real loadedAt: 0
            updateInterval: 3600000
            showCommentCount: false
            onLoadingChanged: { if (!loading) { loadedAt = Date.now(); root.again.restart() } }
            onAuthCodeChanged: root.again.restart()
            onAuthBusyChanged: root.again.restart()
            onNeedsSignInChanged: root.again.restart()
        }
    }

    function icon(name) { return name ? Qt.resolvedUrl("Widgets/QuickLaunch/icons/" + name + ".svg").toString() : "" }
    function show(found, waits) {
        loading = waits || found.some(row => row.loading)
        const same = rows.length === found.length && !!found.length && JSON.stringify(rows) === JSON.stringify(found)
        rows = found
        // Rows drawn the same stay, and so does the selection
        if (same) return
        results.clear()
        results.append(found.map(row => ({ title: String(row.title ?? ""), description: String(row.description ?? ""), icon: row.picture || (row.char ? "" : icon(row.icon)),
            iconText: row.char ?? "", separator: !!row.separator, loading: !!row.loading, provider: row.provider.id, path: row.path ?? "" })))
        results.replaced()
    }
    function given(provider, query, alone) {
        try {
            return provider.results(query, alone)?.map(row => Object.assign(row, { provider })) ?? null
        } catch (error) {
            console.warn("Quick Launch's " + provider.id + " failed:", error)
            return []
        }
    }
    function search(text) {
        query = text
        open = true
        prediction = ""
        const typed = text.replace(/^\s+/, "")
        if (!typed.trim() && homePage)
            return show(active.filter(p => p.prefix).map(p => ({ title: p.prefix, description: "Activate " + p.name, icon: p.icon, provider: p, query: "" })), false)
        const alone = active.find(p => p.prefix && typed.startsWith(p.prefix + " "))
        const asked = alone ? [given(alone, typed.slice(alone.prefix.length).trim(), true)]
            : active.filter(p => !p.prefix && p.match(typed.trim())).map(p => given(p, typed.trim(), false))
        const found = [].concat(...asked.filter(list => list))
        if (!found.length && asked.includes(null)) {
            loading = true
            return
        }
        show(found.slice(0, Math.max(1, Math.min(500, maxResults))), asked.includes(null))
        const app = found.find(row => row.provider.id === "apps" && !row.separator)
        if (text && app && app.title.length > text.length && app.title.toLowerCase().startsWith(text.toLowerCase())) prediction = text + app.title.slice(text.length)
    }
    function refresh() { if (open) search(query) }
    function apply(outcome) { if (outcome === true) closeRequested(); else if (outcome === false) refresh() }
    function execute(row) {
        const one = rows[row]
        if (!one || one.separator) return
        const prefix = one.provider.prefix ? one.provider.prefix + " " : ""
        if (one.query !== undefined) queryRequested(prefix + one.query)
        else if (one.pick) colorPickRequested(prefix)
        else if (one.run) apply(one.run())
    }
    function contextActions(row) {
        return (rows[row]?.menu ?? []).map((one, i) => ({ id: String(i), label: one.label, enabled: true, separatorBefore: !!one.separated }))
    }
    function runContextAction(row, id) { const one = rows[row]?.menu?.[Number(id)]; if (one) apply(one.run()) }
    function preview(row) {
        const one = rows[row]
        if (!one?.preview) return {}
        const out = Object.assign({}, one.preview, { shown: one.provider.shown })
        if (out.icon) out.icon = icon(out.icon)
        // Label and value after each other, for a grid of two columns
        if (out.metadata) out.metadata = [].concat(...out.metadata)
        return out
    }
    function previewAction(row, id, values) { const one = rows[row]; if (one?.edited) apply(one.edited(id, values)) }
    function cancelEdit() { for (const provider of active) provider.cancel?.() }
    function deactivate() {
        open = false
        loading = false
        prediction = ""
        rows = []
        results.clear()
        for (const provider of active) provider.closed?.()
        host.still = {}
        host.forget("random")
    }
    function activate(window) { window?.requestActivate() }

    // The colour picker. Its windows cover the screens, and are left out of what it reads.
    property var lenses: []
    property var lens: null
    property int lensCount: 0
    property bool reading: false
    property var next: null
    property var pixels: []
    function excludeFromCapture(window) {
        window.title = "YASB colour picker " + ++lensCount
        lenses = lenses.filter(one => one).concat(window)
        pixels = []
        QuickAnswers.ask("hide", [window.title])
    }
    function colorsAround(x, y, size) {
        lens = lenses.find(one => one && x >= one.x && y >= one.y && x < one.x + one.width && y < one.y + one.height) ?? null
        if (reading) next = size
        else read(size)
        return pixels
    }
    function read(size) {
        reading = true
        next = null
        QuickAnswers.ask("colors", [size], rows => {
            reading = false
            pixels = (rows[0]?.[0] ?? "").split(",").filter(color => color)
            // Closed meanwhile, or the mouse went on
            if (lens) lens.pixels = pixels
            if (next !== null && lens) read(next)
        })
    }
}
