.pragma library
// GitHub's notifications as rows for the popup. No state and no requests.

function webUrl(item) {
    const repo = item.repository.full_name
    const url = item.subject.url || ""
    switch (item.subject.type) {
    case "PullRequest": return url.replace("api.github.com/repos", "github.com").replace("/pulls/", "/pull/")
    case "Issue":
    case "Discussion": return url.replace("api.github.com/repos", "github.com")
    case "Release": return "https://github.com/" + repo + "/releases"
    case "CheckSuite": return "https://github.com/" + repo + "/actions"
    }
    return item.repository.html_url || ""
}
function rows(page) {
    return page.filter(item => item?.repository && item.subject).map(item => ({
        id: String(item.id), repository: item.repository.full_name, title: item.subject.title, type: item.subject.type,
        url: webUrl(item), unread: !!item.unread, reason: item.reason || "", updated_at: item.updated_at || "",
        subject: item.subject.url || "", comments: null
    }))
}
function nextPage(link) {
    const match = /<(https:\/\/api\.github\.com\/[^>]+)>;[^,]*rel="next"/.exec(link || "")
    return match ? match[1] : ""
}

const PARTS = {
    Issue: ["issue", "state", " comments { totalCount }"],
    PullRequest: ["pullRequest", "state mergedAt isDraft", " comments { totalCount } reviewThreads { totalCount }"],
    Discussion: ["discussion", "isAnswered", " comments { totalCount }"]
}
// One GraphQL query for the state of everything listed; "" when there is nothing to ask
function details(list, counts) {
    const parts = []
    list.forEach((row, i) => {
        const part = PARTS[row.type]
        const match = /\/repos\/([\w.-]+)\/([\w.-]+)\/\w+\/(\d+)$/.exec(row.subject)
        if (part && match)
            parts.push(`n${i}: repository(owner: "${match[1]}", name: "${match[2]}") { ${part[0]}(number: ${match[3]}) { ${part[1]}${counts ? part[2] : ""} } }`)
    })
    return parts.length ? "query {\n" + parts.join("\n") + "\n}" : ""
}
function enrich(list, data) {
    return list.map((row, i) => {
        const found = data?.["n" + i]?.[PARTS[row.type]?.[0]]
        if (!found) return row
        const next = Object.assign({}, row, { state: (found.state || "").toLowerCase(), merged: !!found.mergedAt,
            draft: !!found.isDraft, answered: found.isAnswered })
        if (found.comments) next.comments = found.comments.totalCount + (found.reviewThreads?.totalCount || 0)
        return next
    })
}

function status(row) {
    switch (row.type) {
    case "Issue":
        if (row.state === "open") return ["issue-open", "Open issue"]
        if (row.state === "closed") return ["issue-closed", "Closed issue"]
        break
    case "PullRequest":
        if (row.merged || row.state === "merged") return ["pr-merged", "Merged pull request"]
        if (row.state === "closed") return ["pr-closed", "Closed pull request"]
        if (row.draft) return ["pr-draft", "Draft pull request"]
        if (row.state === "open") return ["pr-open", "Open pull request"]
        break
    case "Discussion":
        if (row.answered === true) return ["discussion-answered", "Answered discussion"]
        if (row.answered === false) return ["discussion", "Discussion"]
        break
    case "Release": return ["release", "Release"]
    case "CheckSuite": return ["checks", "Checks · result unavailable"]
    }
    return ["unknown", (row.type || "Notification") + " · status unavailable"]
}
const REASONS = { review_requested: "Review requested", mention: "Mentioned", team_mention: "Team mention", assign: "Assigned", ci_activity: "CI activity" }
function present(row) {
    const [statusKey, statusLabel] = status(row)
    const parts = [row.repository, REASONS[row.reason] ?? row.reason.replace(/_/g, " ")]
    if (row.comments !== null) parts.push(row.comments + (row.comments === 1 ? " comment" : " comments"))
    return Object.assign({}, row, { statusKey, statusLabel, details: parts.filter(p => p).join(" · ") })
}
