import QtQuick

QtObject {
    readonly property int uptime: Blood.state.uptime ?? 0
    function refresh() { Blood.send("power-refresh") }
    function run(action) {
        if (Blood.state.testing) return
        Blood.send("power " + action)
    }
}
