import QtQuick
import "rows.js" as Rows

QtObject {
    id: root
    readonly property var now: Blood.state.logitech ?? {}
    readonly property ListModel devices: ListModel {}
    readonly property var rows: now.devices ?? []
    readonly property int refreshed: now.refreshed ?? 0
    property bool loading: false
    property double since: 0
    // Long enough to see that something happens, also when no device answers
    readonly property Timer done: Timer { onTriggered: root.loading = false }

    onRowsChanged: Rows.update(devices, rows, "id")
    onRefreshedChanged: if (loading) finish(Math.max(1, 600 - (Date.now() - since)))

    function finish(after) {
        done.interval = after
        done.restart()
    }
    function refresh() {
        if (loading) return
        loading = true
        since = Date.now()
        finish(20000)
        Blood.send("logitech-refresh")
    }
}
