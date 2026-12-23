import QtQuick

QtObject {
    id: endpoint
    required property bool input
    readonly property var sample: (input ? Blood.state.input : Blood.state.output) ?? ({})
    readonly property bool available: sample.available ?? false
    readonly property int volume: sample.volume ?? 0
    readonly property bool muted: sample.muted ?? false
    readonly property string deviceName: sample.deviceName ?? ""
    readonly property var devices: sample.devices ?? []
    property var apps: []

    // Preserve the active slider's mouse grab when a new reading arrives.
    readonly property Component session: Component {
        QtObject {
            property string key
            property string name
            property string process
            property string appId
            property string icon
            property int volume
            property bool muted
        }
    }
    function updateApps() {
        const next = sample.apps ?? []
        if (next.length !== apps.length || next.some((row, i) => row.key !== apps[i].key)) {
            for (const row of apps) row.destroy()
            apps = next.map(row => session.createObject(endpoint, row))
        } else {
            next.forEach((row, i) => Object.assign(apps[i], row))
        }
    }
    Component.onCompleted: updateApps()
    onSampleChanged: if (session && apps) updateApps()

    function send(command) { Blood.send((input ? "input " : "output ") + command) }
    function percent(value) { return Math.max(0, Math.min(100, Math.round(value))) }
    function refreshApps() { send("refresh") }
    function toggleMute() { if (available) send("toggle") }
    function setVolume(level) { if (available) send("level " + percent(level)) }
    function setDevice(id) { send("device " + id) }
    function setAppMuted(key, muted) { send("app-mute " + (muted ? 1 : 0) + " " + key) }
    function setAppVolume(key, level) { send("app-level " + percent(level) + " " + key) }
    function beep() { Blood.send("alarm-beep") }
}
