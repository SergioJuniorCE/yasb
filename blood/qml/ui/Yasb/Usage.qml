pragma Singleton
import QtQuick

// The same cumulative counters feed every monitor. Sample once per change, including
// when several bars are open. Only deltas within a continuous session count.
QtObject {
    property var levels: []
    property var hourly: []
    property var daily: []
    property real updatedAt: 0
    property var previous: null
    readonly property var network: Blood.state.traffic
    readonly property var battery: Blood.state.battery

    function observeBattery() {
        if (battery?.percent === undefined) return
        const now = Date.now()
        const last = levels[levels.length - 1]
        if (last && now - last.stamp < 60000 && last.pluggedIn === battery.pluggedIn) return
        levels = levels.slice(-10079).concat([{ stamp: now, percent: battery.percent, pluggedIn: battery.pluggedIn }])
    }
    onBatteryChanged: observeBattery()

    function add(rows, stamp, down, up, limit) {
        const last = rows[rows.length - 1]
        if (last?.stamp === stamp) {
            return rows.slice(0, -1).concat([{ stamp, downloaded: last.downloaded + down, uploaded: last.uploaded + up }])
        }
        return rows.slice(1 - limit).concat([{ stamp, downloaded: down, uploaded: up }])
    }
    onNetworkChanged: {
        if (!network?.connected) { previous = null; return }
        const prior = previous
        // The charts follow once a minute, as in YASB 3. The counters add up, so nothing is lost in between
        if (prior && prior.adapterName === network.adapterName && Date.now() - updatedAt < 60000
            && network.sessionDownloaded >= prior.sessionDownloaded) return
        previous = network
        updatedAt = Date.now()
        const date = new Date(updatedAt)
        const hour = date.setMinutes(0, 0, 0)
        const day = date.setHours(0, 0, 0, 0)
        const fresh = !prior || prior.adapterName !== network.adapterName
        const down = fresh ? 0 : Math.max(0, network.sessionDownloaded - prior.sessionDownloaded)
        const up = fresh ? 0 : Math.max(0, network.sessionUploaded - prior.sessionUploaded)
        hourly = add(hourly.filter(p => p.stamp >= day), hour, down, up, 25)
        daily = add(daily, day, down, up, 30)
    }
    readonly property bool loading: false
}
