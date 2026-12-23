import QtQuick
import "rows.js" as Rows

// Brightness and contrast of every display that lets them be set.
QtObject {
    id: root
    property var window: null
    // Seconds between reads of external monitors, 0 for none
    property int pollInterval: 60
    readonly property ListModel displays: ListModel {}
    readonly property var rows: Blood.state.displays ?? []
    // The display under the bar
    readonly property int monitor: Number(Blood.state.monitorHandles?.[window?.modelData?.screen] ?? 0)
    readonly property int brightness: rows.find(row => row.monitor === monitor)?.brightness ?? -1
    readonly property bool available: brightness >= 0

    onRowsChanged: Rows.update(displays, rows, "monitor")
    onPollIntervalChanged: refresh()
    Component.onCompleted: refresh()

    function level(display, contrast, value) {
        Blood.send("display-level " + display + " " + contrast + " " + Math.max(0, Math.min(100, Math.round(value))))
    }
    function setBrightness(value) { if (available) level(monitor, 0, value) }
    function setDisplayBrightness(display, value) { level(display, 0, value) }
    function setDisplayContrast(display, value) { level(display, 1, value) }
    function refresh() { Blood.send("displays-refresh " + Math.max(0, pollInterval)) }

    // The night may cross midnight
    function isNight(start, end, now = new Date()) {
        const minutes = text => {
            const [, h, m] = /^(\d\d):(\d\d)/.exec(text) ?? []
            return h < 24 && m < 60 ? h * 60 + Number(m) : NaN
        }
        const from = minutes(start), to = minutes(end)
        const at = now.getHours() * 60 + now.getMinutes() + now.getSeconds() / 60
        if (isNaN(from) || isNaN(to)) return false
        return from <= to ? from <= at && at <= to : at >= from || at <= to
    }
}
