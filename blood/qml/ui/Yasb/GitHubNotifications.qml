import QtQuick
import "github.js" as GitHub

QtObject {
    id: root
    property string token
    property int updateInterval: 300000
    property int maxNotifications: 50
    property bool onlyUnread: false
    property list<string> reasonFilters: []
    property bool showCommentCount: true

    // The configured token, or the one from this app's sign-in. Blood keeps the latter encrypted.
    readonly property bool configured: token.trim() !== ""
    readonly property string secret: configured ? token.trim() : Blood.state.githubToken ?? ""
    property var items: []
    property bool loading: false
    property string problem: ""
    property bool rejected: false
    property var drop: null

    readonly property var matching: {
        const reasons = Array.from(reasonFilters).filter(r => r).map(r => r.toLowerCase())
        return reasons.length ? items.filter(item => reasons.includes(item.reason.toLowerCase())) : items
    }
    readonly property int unreadCount: matching.filter(item => item.unread).length
    readonly property var notifications: matching.filter(item => !onlyUnread || item.unread).map(GitHub.present)
    readonly property bool needsSignIn: secret === "" || (rejected && !configured)
    readonly property string error: rejected ? configured ? "GitHub rejected the token. Update or remove it."
        : "GitHub signed YASB out. Sign in again." : problem

    readonly property var query: [secret, maxNotifications, showCommentCount]
    onQueryChanged: Qt.callLater(refresh)
    Component.onDestruction: { if (drop) drop(); cancelSignIn() }
    onSecretChanged: { items = []; rejected = false; problem = "" }

    readonly property Timer poll: Timer {
        interval: Math.max(60000, Math.min(3600000, root.updateInterval))
        repeat: true
        running: root.secret !== "" && !root.rejected && !Blood.state.testing
        onTriggered: root.refresh()
    }

    function api(method, url, body, done) {
        const headers = { Authorization: "Bearer " + secret, Accept: "application/vnd.github+json" }
        if (body) headers["Content-Type"] = "application/json"
        return Web.request(method, url, headers, body ? JSON.stringify(body) : undefined, 15000, done)
    }
    function refresh() {
        if (drop) drop()
        drop = null
        loading = false
        if (secret === "" || Blood.state.testing) return
        loading = true
        const most = Math.max(1, Math.min(100, maxNotifications))
        page("https://api.github.com/notifications?all=true&participating=false&per_page=" + Math.min(most, 50), [], most)
    }
    function page(url, before, most) {
        drop = api("GET", url, null, (status, text, xhr) => {
            drop = null
            const answer = Web.json(text)
            if (status !== 200 || !Array.isArray(answer)) {
                loading = false
                rejected = status === 401
                if (rejected) items = []
                problem = !status ? "Could not connect to GitHub." : status === 200 ? "Could not fetch GitHub notifications."
                    : "GitHub returned HTTP " + status + "."
                return
            }
            const list = before.concat(GitHub.rows(answer)).slice(0, most)
            const next = GitHub.nextPage(xhr.getResponseHeader("Link"))
            if (next && answer.length && list.length < most) return page(next, list, most)
            rejected = false
            problem = ""
            const query = GitHub.details(list, showCommentCount)
            if (!query) { loading = false; items = list; return }
            drop = api("POST", "https://api.github.com/graphql", { query }, (status, text) => {
                drop = null
                loading = false
                items = GitHub.enrich(list, Web.json(text)?.data)
            })
        })
    }
    function read(ids) { items = items.map(item => ids.includes(item.id) ? Object.assign({}, item, { unread: false }) : item) }
    function markRead(id) {
        if (!items.some(item => item.id === id && item.unread)) return
        read([id])
        api("PATCH", "https://api.github.com/notifications/threads/" + encodeURIComponent(id), null, null)
    }
    function markAllRead() {
        const ids = matching.filter(item => item.unread).map(item => item.id)
        // GitHub can only mark everything, which would include what the filters hide
        if (matching.length !== items.length || Array.from(reasonFilters).some(r => r)) { ids.forEach(markRead); return }
        read(ids)
        api("PUT", "https://api.github.com/notifications", { last_read_at: new Date().toISOString().replace(/\.\d+Z/, "Z") }, null)
    }
    function visit(url) { return /^https:\/\/github\.com\//.test(url) && Qt.openUrlExternally(url) }
    function openNotification(id) {
        const item = items.find(item => item.id === id)
        if (item && visit(item.url)) markRead(id)
    }

    // GitHub's device sign-in, with YASB's public client ID
    readonly property string client: "Ov23li0KAXuxNzbEl9Jy"
    property bool authBusy: false
    property string authCode: ""
    property string authUrl: ""
    property string device: ""
    property var dropAuth: null
    readonly property Timer ask: Timer { onTriggered: root.exchange() }
    function form(url, values, done) {
        const body = Object.keys(values).map(key => key + "=" + encodeURIComponent(values[key])).join("&")
        dropAuth = Web.request("POST", url, { Accept: "application/json", "Content-Type": "application/x-www-form-urlencoded" }, body, 15000,
            (status, text) => { dropAuth = null; done(status, Web.json(text)) })
    }
    function signIn() {
        if (authBusy || Blood.state.testing) return
        authBusy = true
        problem = ""
        form("https://github.com/login/device/code", { client_id: client, scope: "notifications" }, (status, answer) => {
            if (!answer?.device_code) return failSignIn(answer?.error_description || "Could not start GitHub sign-in.")
            device = answer.device_code
            authCode = answer.user_code
            authUrl = answer.verification_uri
            ask.interval = Math.max(5, answer.interval || 5) * 1000
            ask.start()
        })
    }
    function exchange() {
        form("https://github.com/login/oauth/access_token",
             { client_id: client, device_code: device, grant_type: "urn:ietf:params:oauth:grant-type:device_code" }, (status, answer) => {
            if (answer?.access_token) {
                cancelSignIn()
                rejected = false
                Blood.send("github-token " + answer.access_token)
                return
            }
            switch (answer?.error) {
            case "slow_down": ask.interval += 5000 // fall through
            case "authorization_pending": ask.restart(); return
            case "expired_token": return failSignIn("Device code expired.\nPlease try again.")
            case "access_denied": return failSignIn("Authorization was denied.")
            }
            failSignIn(answer?.error ? "Authorization failed: " + answer.error : "Network error.\nCheck your internet connection.")
        })
    }
    function cancelSignIn() {
        if (dropAuth) dropAuth()
        dropAuth = null
        ask.stop()
        authBusy = false
        authCode = authUrl = device = ""
    }
    function failSignIn(message) { cancelSignIn(); problem = message }
    function openSignInPage() { visit(authUrl) }
    readonly property TextEdit clipboard: TextEdit { visible: false }
    function copyCode() {
        clipboard.text = authCode
        clipboard.selectAll()
        clipboard.copy()
        clipboard.text = ""
    }
}
