pragma Singleton
import QtQuick

// What every Updates widget shares: the versions to skip, and how often each source is looked at.
QtObject {
    id: root
    readonly property var versions: Blood.state.updatesSkipped ?? {}
    property var watchers: []

    function set(source, id, entry) {
        const all = JSON.parse(JSON.stringify(versions))
        all[source] = Object.assign({}, all[source])
        if (entry) all[source][id] = entry
        else delete all[source][id]
        Blood.state.updatesSkipped = all
        Blood.send("updates-skip " + JSON.stringify(all))
    }
    function watch(who, intervals) {
        watchers = watchers.filter(entry => entry.who !== who).concat({ who, intervals })
        Qt.callLater(tell)
    }
    // Without a word to Blood, as a reload replaces the widgets
    function leave(who) { watchers = watchers.filter(entry => entry.who !== who) }
    function tell() {
        const soonest = [0, 1, 2].map(i => watchers.map(entry => entry.intervals[i]).filter(n => n > 0).reduce((a, b) => a ? Math.min(a, b) : b, 0))
        if (watchers.length) Blood.send("updates-watch " + soonest.join(" "))
    }
}
