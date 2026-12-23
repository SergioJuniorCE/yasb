.pragma library
.import "shared.js" as S
.import "lists.js" as Lists
// The web: searches, Hacker News and GitHub's notifications.

function search(host, config) {
    const icon = "web-search", engines = Object.assign({}, Lists.ENGINES)
    for (const one of Array.from(config.custom_engines ?? [])) if (one?.engine && one.url) engines[one.engine] = one
    for (const name of Array.from(config.remove_engines ?? [])) delete engines[name]
    const wanted = config.engine ?? "google", names = Object.keys(engines)
    const order = names.filter(name => name === wanted).concat(names.filter(name => name !== wanted)).map(name => engines[name])
    return {
        name: "Web Search", placeholder: "Search the web...", icon, match: text => text !== "",
        results: query => !query ? [{ title: `Search ${order[0]?.name ?? "the web"}...`, description: "Type your search query", icon }]
            : order.map(one => ({ title: `Search ${one.name} for "${query}"`, description: one.description ?? "", icon: /^[a-z-]+$/.test(one.icon ?? "") ? one.icon : icon,
                run() { host.open(one.url.replace("{}", () => encodeURIComponent(query).replace(/%20/g, "+"))); return true } }))
    }
}

const TOPICS = { frontpage: ["Front Page", "Top stories on Hacker News right now"], newest: ["Newest", "Most recently submitted stories"], best: ["Best", "Highest-voted stories overall"],
    ask: ["Ask HN", "Questions and discussions from the community"], show: ["Show HN", "Community projects and launches"], jobs: ["Jobs", "Job postings from YC companies"],
    bestcomments: ["Best Comments", "Highly voted comments from across Hacker News"], active: ["Active", "Posts with the most active ongoing discussions"] }
function stories(xml) {
    return S.all(xml, /<item>([\s\S]*?)<\/item>/g).map(([, item]) => {
        const part = name => { const found = new RegExp(`<${name}[^>]*>([\\s\\S]*?)</${name}>`).exec(item); return found ? S.unescape(found[1]).trim() : "" }
        const count = name => { const found = new RegExp(name + ":\\s*(\\d+)", "i").exec(part("description")); return found ? Number(found[1]) : null }
        return { title: part("title") || "Untitled", link: part("link"), creator: part("dc:creator"), date: part("pubDate"), points: count("Points"), comments: count("Comments"), comments_url: part("comments") }
    })
}
function ago(text) {
    const at = new Date(text), minutes = Math.floor((Date.now() - at.getTime()) / 60000), days = Math.floor(minutes / 1440)
    if (isNaN(minutes)) return text
    return minutes < 1 ? "just now" : minutes < 60 ? minutes + "m ago" : days < 1 ? Math.floor(minutes / 60) + "h ago" : days === 1 ? "1 day ago" : days < 30 ? days + " days ago" : S.time("%b %d, %Y", at)
}
function news(host, config) {
    const icon = "hacker-news", ttl = config.cache_ttl ?? 300
    const tiles = keys => keys.map(key => ({ title: TOPICS[key][0], description: TOPICS[key][1], icon, query: key + " " }))
    const web = url => /^https?:\/\//i.test(url)
    function row(one) {
        return { title: one.title, icon, run() { if (!web(one.link)) return undefined; host.open(one.link); return true },
            description: [one.points !== null && one.points + " points", one.comments !== null && one.comments + " comments", one.creator && "by " + one.creator, one.date && ago(one.date)].filter(x => x).join(" │ "),
            menu: (web(one.comments_url) ? [{ label: "Open HN comments", run() { host.open(one.comments_url); return true } }] : []).concat(one.link ? { label: "Copy URL", run() { host.copy(one.link) } } : []) }
    }
    return {
        name: "Hacker News", placeholder: "Search Hacker News...", icon, match: () => true,
        results(query) {
            if (!query) return tiles(Object.keys(TOPICS))
            const q = query.toLowerCase(), [, first, rest] = /^(\S+)\s*(.*)$/.exec(query), known = first.toLowerCase() in TOPICS
            const some = known ? [] : Object.keys(TOPICS).filter(key => [key].concat(TOPICS[key]).some(text => text.toLowerCase().includes(q)))
            if (some.length) return tiles(some)
            const topic = known ? first.toLowerCase() : "newest", word = known ? rest : query, key = topic + ":" + word
            const kept = host.kept("hacker_news")?.[key], fresh = kept?.items && Date.now() / 1000 - kept.ts < ttl
            if (fresh) return Array.from(kept.items).map(row)
            // Not for every letter typed
            const got = !word || host.settled("news", key) ? host.cached("news:" + key, 60000, done => {
                host.get(`https://hnrss.org/${topic}?count=${config.max_items ?? 30}${word ? "&q=" + encodeURIComponent(word) : ""}`, (status, text) => {
                    if (status !== 200) return done("failed")
                    const now = Date.now() / 1000, all = Object.assign({}, host.kept("hacker_news"))
                    for (const old in all) if (!(now - all[old]?.ts < ttl * 6)) delete all[old]
                    all[key] = { ts: now, items: stories(text) }
                    host.keep("hacker_news", all)
                    done("ok")
                })
            }) : undefined
            if (got !== "failed") return kept?.items && got ? Array.from(kept.items).map(row) : null
            return kept?.items ? Array.from(kept.items).map(row) : [{ title: "Failed to load stories", description: "Check your internet connection and try again", icon }]
        }
    }
}

const PICTURES = { "issue-open": "github-issue-open", "issue-closed": "github-issue-closed", "pr-merged": "github-pr-merged", "pr-closed": "github-pr-closed", "pr-draft": "github-pr-draft",
    "pr-open": "github-pr-open", discussion: "github-discussion", "discussion-answered": "github-discussion", release: "github-release", checks: "github-checksuite" }
const REASONS = { assign: "Assigned", author: "Author", comment: "Comment", ci_activity: "CI Activity", invitation: "Invitation", manual: "Manual", mention: "Mentioned",
    review_requested: "Review requested", security_alert: "Security alert", state_change: "State change", subscribed: "Subscribed", team_mention: "Team mention", approval_requested: "Approval requested" }
function short(text) {
    const minutes = Math.floor((Date.now() - new Date(text).getTime()) / 60000)
    return isNaN(minutes) ? "" : minutes < 1 ? "now" : minutes < 60 ? minutes + "m" : minutes < 1440 ? Math.floor(minutes / 60) + "h" : Math.floor(minutes / 1440) + "d"
}
function github(host) {
    const icon = "github"
    function row(hub, one) {
        const number = /\/(\d+)\/?$/.exec(one.url)
        return { title: one.type ? `${one.type}: ${one.title}` : one.title, icon: PICTURES[one.statusKey] ?? icon,
            description: [number && "#" + number[1], one.repository, REASONS[one.reason] ?? one.reason].filter(x => x).join(" · ") + "  " + short(one.updated_at),
            run() { hub.openNotification(one.id); return true },
            menu: [{ label: "Copy URL", run() { host.copy(one.url) } }].concat(one.unread ? { label: "Mark as read", run() { hub.markRead(one.id); return false } } : [],
                { label: "Mark all as read", separated: true, run() { hub.markAllRead(); return false } }, { label: "Refresh", run() { hub.refresh(); return false } }) }
    }
    return {
        name: "GitHub", placeholder: "GitHub Notifications", icon, match: () => true,
        results(query) {
            const hub = host.github()
            if (!hub) return null
            if (hub.authCode) return [{ title: `Enter ${hub.authCode} on GitHub`, description: "Copies the code and opens GitHub, then this list updates on its own", icon,
                run() { hub.copyCode(); hub.openSignInPage() } }, { title: "Cancel sign-in", icon, run() { hub.cancelSignIn(); return false } }]
            if (hub.authBusy) return [{ title: "Connecting to GitHub...", icon, loading: true }]
            if (hub.needsSignIn) return [{ title: "Sign in to GitHub", description: hub.error.replace(/\n/g, " ") || "Authorize YASB with a code on GitHub", icon, run() { hub.signIn(); return false } }]
            if (Date.now() - hub.loadedAt > 60000 && !hub.loading) hub.refresh()
            if (!hub.loadedAt) return [{ title: "Fetching notifications...", description: "Loading from GitHub", icon, loading: true }]
            const all = Array.from(hub.notifications), q = query.toLowerCase()
            if (hub.error && !all.length) return [{ title: "Failed to fetch notifications", description: hub.error, icon }]
            const some = S.sorted(all.filter(one => [one.title, one.repository, one.type, one.reason].some(text => text.toLowerCase().includes(q))),
                (a, b) => a.updated_at < b.updated_at ? 1 : a.updated_at > b.updated_at ? -1 : 0)
            const fresh = some.filter(one => one.unread), read = some.filter(one => !one.unread)
            const out = fresh.length ? [{ title: "Unread", separator: true }].concat(fresh.map(one => row(hub, one)), read.length ? { title: "Read", separator: true } : []) : []
            return out.concat(read.map(one => row(hub, one))).concat(some.length ? [] : { title: "No notifications", description: "You're all caught up!", icon })
        }
    }
}
