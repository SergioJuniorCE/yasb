import QtQuick

// Windows makes the requests on its own threads, which also gives the certificate's last day.
QtObject {
    id: root
    property var servers: []
    property var options: ({})
    property var pending: ({})
    property var answers: ({})
    property int round: 0
    property bool configured: false
    property bool loading: false
    property string error: ""
    property date updated: new Date(NaN)
    property var results: []

    function configure(list, verify, certificates, timeout, interval, warning, notifyOffline, notifySsl) {
        const next = []
        for (const entry of Array.from(list)) {
            const url = String((typeof entry === "string" ? entry : entry?.url) ?? "").trim()
            if (!url) continue
            next.push({ name: String(entry.name ?? "").trim() || url,
                url: /^[a-z][a-z\d+.-]*:\/\//i.test(url) ? url : (certificates ? "https://" : "http://") + url.replace(/^\/\//, "") })
        }
        const settings = { verify, certificates, timeout: Math.max(1, Math.min(30, timeout)), interval: Math.max(10, Math.min(36000, interval)) }
        if (JSON.stringify([next, settings]) === JSON.stringify([servers, options])) return
        servers = next
        options = settings
        results = []
        updated = new Date(NaN)
        loading = false
        configured = next.length > 0
        timer.stop()
        if (configured) refresh()
    }
    function refresh() {
        if (!configured || loading) return
        loading = true
        error = ""
        answers = {}
        // The number tells this widget's round from any other's
        round = ServerRounds.next()
        servers.forEach((server, i) => Blood.send(["server-check", round * 256 + i, options.timeout,
            options.verify ? 1 : 0, options.certificates ? 1 : 0, server.url].join(" ")))
        limit.restart()
    }
    readonly property var news: Blood.state.serverResults
    onNewsChanged: {
        if (!loading) return
        for (const row of news ?? [])
            if (Math.floor(row.id / 256) === round) answers[row.id % 256] = row
        if (Object.keys(answers).length === servers.length) finish()
    }
    function finish() {
        limit.stop()
        results = servers.map((server, i) => {
            const row = answers[i] ?? { code: 0 }
            const answered = row.code > 0
            return { name: server.name, url: server.url, status: answered && row.code < 500 ? "Online" : "Offline",
                response_time: answered ? row.ms : null, response_code: answered ? row.code : null,
                ssl: answered && row.code < 500 ? row.ssl : null }
        })
        updated = new Date()
        loading = false
        timer.restart()
    }
    readonly property Timer timer: Timer { interval: (root.options.interval ?? 300) * 1000; onTriggered: root.refresh() }
    // Redirects and slow phases can outlast one timeout
    readonly property Timer limit: Timer { interval: (root.options.timeout ?? 5) * 4000 + 2000; onTriggered: root.finish() }
}
