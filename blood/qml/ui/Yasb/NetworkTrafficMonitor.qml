import QtQuick

QtObject {
    property int updateInterval
    property string interfaceName
    readonly property var data: Object.assign({
        connected: false, isWifi: false, adapterName: "", ipAddress: "", profileName: "",
        downloadRate: 0, uploadRate: 0, sessionDownloaded: 0, sessionUploaded: 0, sessionSeconds: 0
    }, Blood.state.traffic, { sessionSeconds: Blood.state.trafficSeconds ?? 0 })
    readonly property QtObject history: Usage
    readonly property string error: interfaceName && interfaceName !== "auto" && interfaceName !== data.adapterName
        ? qsTr("Following the default adapter") : ""
    readonly property bool loading: false
    function reset() { Blood.send("traffic-reset") }
    function refresh() { Blood.send("traffic-refresh") }
}
