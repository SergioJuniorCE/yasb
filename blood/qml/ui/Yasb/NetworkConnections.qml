import QtQuick

QtObject {
    // Milliseconds between looks at the signal, where Windows does not tell of its changes
    property int signalInterval: 1000
    readonly property var primary: Object.assign({ kind: "none", name: "", ssid: "", mobileType: "", adapter: "", adapterId: "", ipAddress: "",
        connectivity: "none", metered: false, signal: -1 }, Blood.state.network)

    function tell() { Blood.send("network-interval " + Math.max(500, Math.min(60000, signalInterval))) }
    onSignalIntervalChanged: tell()
    Component.onCompleted: tell()
}
