import QtQuick

// Every app and group of the launchpad in the user's order, the same in every launchpad and saved between runs.
// `items` holds app ids and groups, { name, apps }; the rows are kept in step with it. Hidden apps are in no row.
ListModel {
    id: root
    readonly property string newGroup: "New group"
    property var items: []
    property var concealed: []
    property var installed: []
    property bool synced: false
    // The installed apps the user hid, in the order they were hidden
    readonly property var hidden: concealed.filter(app => installed.includes(app))
    signal replaced()

    function row(item) {
        const group = typeof item !== "string"
        return { group, appId: group ? "" : item, name: group ? item.name : "", appIds: JSON.stringify(group ? item.apps : []) }
    }
    function load(saved) {
        const text = value => typeof value === "string"
        items = (Array.isArray(saved?.order) ? saved.order : []).filter(item => text(item) || (item && typeof item === "object"))
            .map(item => text(item) ? item : { name: String(item.name || newGroup), apps: (Array.isArray(item.apps) ? item.apps : []).filter(text) })
        concealed = (Array.isArray(saved?.hidden) ? saved.hidden : []).filter(text)
    }
    // Keeps the installed apps in their place, adds new ones at the end and drops the rest
    function sync(apps) {
        installed = apps
        const known = new Set(apps.filter(app => !concealed.includes(app)))
        const placed = new Set()
        const wanted = app => known.has(app) && !placed.has(app) && !!placed.add(app)
        const next = []
        for (const item of items) {
            if (typeof item === "string") {
                if (wanted(item)) next.push(item)
                continue
            }
            const kept = item.apps.filter(wanted)
            if (kept.length > 1) next.push({ name: item.name, apps: kept })
            else if (kept.length) next.push(kept[0])
        }
        next.push(...apps.filter(wanted))
        if (synced && JSON.stringify(next) === JSON.stringify(items)) return
        items = next
        synced = true
        clear()
        append(next.map(row))
        replaced()
        save()
    }
    function save() { Blood.send("launchpad-save " + JSON.stringify({ order: items, hidden: concealed })) }
    function commit() { save() }

    function put(at, item) { items.splice(at, 0, item); insert(at, row(item)) }
    function drop(at) { items.splice(at, 1); remove(at) }
    function redraw(at) { set(at, row(items[at])) }
    function groupAt(at) { return at >= 0 && at < items.length && typeof items[at] !== "string" ? items[at] : null }

    // Moves a row before the one now at `before`. ListModel's own move means something else
    function shift(source, before) {
        if (source < 0 || source >= items.length || before < 0 || before > items.length || before === source || before === source + 1) return
        const at = before > source ? before - 1 : before
        items.splice(at, 0, items.splice(source, 1)[0])
        move(source, at, 1)
    }
    // Drops an app on a row, which makes a group or joins it. The group's row then, or -1
    function group(source, target) {
        const app = items[source]
        if (source === target || typeof app !== "string" || target < 0 || target >= items.length) return -1
        const onto = groupAt(target)
        items[target] = onto ? { name: onto.name, apps: onto.apps.concat([app]) } : { name: newGroup, apps: [items[target], app] }
        redraw(target)
        drop(source)
        save()
        return source < target ? target - 1 : target
    }
    // Takes an app out of a group and places it before the row now at `before`. Its row then, or -1
    function takeOut(at, app, before) {
        const from = groupAt(at)
        if (!from || !from.apps.includes(app)) return -1
        const kept = from.apps.filter(other => other !== app)
        items[at] = kept.length === 1 ? kept[0] : { name: from.name, apps: kept }
        redraw(at)
        const place = Math.max(0, Math.min(before, items.length))
        put(place, app)
        save()
        return place
    }
    // Takes apps from wherever they are, and says how many rows that were above `before` are gone
    function take(apps, before) {
        let gone = 0
        for (let at = items.length - 1; at >= 0; --at) {
            const from = groupAt(at)
            if (from) {
                const kept = from.apps.filter(app => !apps.includes(app))
                if (kept.length === from.apps.length) continue
                if (kept.length) {
                    items[at] = kept.length > 1 ? { name: from.name, apps: kept } : kept[0]
                    redraw(at)
                    continue
                }
            } else if (!apps.includes(items[at])) continue
            drop(at)
            if (at < before) ++gone
        }
        return gone
    }
    function hide(apps) {
        const hiding = [...new Set(apps)].filter(app => !concealed.includes(app))
        if (!hiding.length) return
        take(hiding, 0)
        concealed = concealed.concat(hiding)
        save()
    }
    function unhide(apps) {
        const showing = concealed.filter(app => apps.includes(app))
        if (!showing.length) return
        concealed = concealed.filter(app => !showing.includes(app))
        for (const app of showing) if (installed.includes(app)) put(items.length, app)
        save()
    }
    // Makes a group of these apps in the place of the first of them. Its row, or -1 for fewer than two
    function groupApps(wanted) {
        const apps = []
        let first = -1
        items.forEach((item, at) => {
            const members = (typeof item === "string" ? [item] : item.apps).filter(app => wanted.includes(app))
            if (members.length && first < 0) first = at
            apps.push(...members)
        })
        if (apps.length < 2) return -1
        const at = first - take(apps, first)
        put(at, { name: newGroup, apps })
        save()
        return at
    }
    function ungroup(at) {
        const from = groupAt(at)
        if (!from) return
        drop(at)
        from.apps.forEach((app, i) => put(at + i, app))
        save()
    }
    function moveInGroup(at, app, before) {
        const from = groupAt(at)
        const source = from ? from.apps.indexOf(app) : -1
        if (source < 0 || before === source || before === source + 1 || before < 0 || before > from.apps.length) return
        const apps = from.apps.filter(other => other !== app)
        apps.splice(before > source ? before - 1 : before, 0, app)
        items[at] = { name: from.name, apps }
        redraw(at)
        save()
    }
    function renameGroup(at, name) {
        const from = groupAt(at)
        const next = name.trim() || newGroup
        if (!from || next === from.name) return
        items[at] = { name: next, apps: from.apps }
        redraw(at)
        save()
    }
    function rowOf(app) { return items.indexOf(app) }
    function appAt(at) { return typeof items[at] === "string" ? items[at] : "" }
    function isGroup(at) { return groupAt(at) !== null }
    function nameOf(at) { return groupAt(at)?.name ?? "" }
    function appsOf(at) { return (groupAt(at)?.apps ?? []).slice() }
}
