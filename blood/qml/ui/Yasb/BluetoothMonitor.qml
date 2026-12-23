import QtQuick
import "rows.js" as Rows

QtObject {
    id: root
    property bool watching: false
    readonly property var now: Blood.state.bluetooth ?? {}
    readonly property bool radioOn: now.radioOn ?? false
    readonly property var connected: radioOn ? Array.from(now.connected ?? []) : []
    readonly property ListModel devices: ListModel {}
    // Found by the last scan, and not paired
    readonly property ListModel nearby: ListModel {}
    readonly property var deviceRows: Blood.state.bluetoothDevices ?? []
    readonly property var nearbyRows: Blood.state.bluetoothNearby ?? []
    readonly property bool busy: now.busy ?? false
    readonly property string pending: now.pending ?? ""
    readonly property string error: now.error ?? ""

    onDeviceRowsChanged: Rows.update(devices, deviceRows, "address")
    onNearbyRowsChanged: Rows.update(nearby, nearbyRows, "address")
    onWatchingChanged: if (watching) refresh()

    function refresh() { Blood.send("bluetooth refresh") }
    function scan() { Blood.send("bluetooth scan") }
    function setRadio(on) { Blood.send("bluetooth " + (on ? "on" : "off")) }
    function connectDevice(address) { if (!pending) Blood.send("bluetooth-connect " + address) }
    function disconnectDevice(address) { if (!pending) Blood.send("bluetooth-disconnect " + address) }
}
