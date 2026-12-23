import QtQuick

QtObject {
    id: root
    property bool windowsUpdate: true
    property bool winget: true
    property bool scoop: true
    property int windowsInterval: 86400000
    property int packageInterval: 14400000
    property var exclude: []

    readonly property var known: [
        { id: "windows", name: "Windows Update", on: windowsUpdate, state: Blood.state.updatesWindows ?? {} },
        { id: "winget", name: "Winget", on: winget, state: Blood.state.updatesWinget ?? {} },
        { id: "scoop", name: "Scoop", on: scoop, state: Blood.state.updatesScoop ?? {} }
    ].filter(source => source.on)
    readonly property var updates: {
        const words = Array.from(exclude).map(word => String(word).trim().toLowerCase()).filter(word => word)
        const all = []
        for (const source of known)
            for (const update of source.state.updates ?? []) {
                const text = (update.name + " " + update.id).toLowerCase()
                if (words.some(word => text.includes(word))) continue
                if (UpdatesStore.versions[source.id]?.[update.id]?.version === update.availableVersion) continue
                all.push(Object.assign({ source: source.id }, update))
            }
        return all
    }
    readonly property int count: updates.length
    readonly property var sources: known.map(source => ({
        id: source.id, name: source.name, installed: source.state.installed ?? false, checking: source.state.checking ?? false,
        installing: source.state.installing ?? false, error: source.state.error ?? "", checked: new Date(source.state.checked || NaN),
        count: updates.filter(update => update.source === source.id).length
    }))
    readonly property bool checking: sources.some(source => source.checking)
    readonly property bool restartRequired: known.some(source => source.state.restart ?? false)
    readonly property var checked: new Date(Math.max(0, ...known.map(source => source.state.checked ?? 0)) || NaN)
    readonly property var skipped: {
        const all = []
        for (const source of Object.keys(UpdatesStore.versions))
            for (const [id, entry] of Object.entries(UpdatesStore.versions[source] ?? {}))
                all.push({ source, id, name: entry?.name ?? id, version: entry?.version ?? "" })
        return all
    }
    // 0 for a source that is off
    readonly property var intervals: [windowsUpdate ? windowsInterval : 0, winget ? packageInterval : 0, scoop ? packageInterval : 0]
    onIntervalsChanged: UpdatesStore.watch(root, intervals)
    Component.onCompleted: UpdatesStore.watch(root, intervals)
    Component.onDestruction: UpdatesStore.leave(root)

    function check(source) { Blood.send("updates-check " + (source || "all")) }
    function install(source, ids) { Blood.send("updates-install " + JSON.stringify({ source, ids: Array.from(ids).join("\n") })) }
    function skip(source, id) {
        const update = updates.find(update => update.source === source && update.id === id)
        if (update) UpdatesStore.set(source, id, { name: update.name, version: update.availableVersion })
    }
    function restore(source, id) { UpdatesStore.set(source, id, null) }
}
