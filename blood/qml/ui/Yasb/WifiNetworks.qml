import QtQuick
import "rows.js" as Rows

QtObject {
    id: root
    property bool watching: false
    property bool counted: false
    readonly property var now: Blood.state.wifi ?? {}
    readonly property ListModel networks: ListModel {}
    readonly property var rows: Blood.state.wifiNetworks ?? []
    readonly property bool available: now.available ?? false
    readonly property bool enabled: now.enabled ?? true
    readonly property bool scanning: now.scanning ?? false
    readonly property bool connecting: now.connecting ?? false
    // Empty for a hidden network
    readonly property string connectingTo: now.connectingTo ?? ""
    readonly property string error: now.error ?? ""

    function count(on) {
        if (on === counted) return
        counted = on
        WifiWatch.count += on ? 1 : -1
    }
    onWatchingChanged: count(watching)
    onRowsChanged: Rows.update(networks, rows, "ssid")
    Component.onDestruction: count(false)

    function run(what, more) { Blood.send("wifi " + JSON.stringify(Object.assign({ do: what }, more))) }
    function scan() { run("scan") }
    function setEnabled(on) { run("power", { on }) }
    function connectTo(ssid, password, autoConnect) { run("join", { ssid, password, on: autoConnect }) }
    function connectHidden(ssid, password, autoConnect) { run("join-hidden", { ssid, password, on: autoConnect }) }
    function disconnectNetwork() { run("leave") }
    function forget(ssid) { run("forget", { ssid }) }
    function setAutoConnect(ssid, autoConnect) { run("auto", { ssid, on: autoConnect }) }
}
