import QtQuick
import "taskbar.js" as Taskbar

// The pinned apps and open windows of one taskbar widget, and acting on them.
QtObject {
    id: root
    property string screenName: ""
    property bool onlyVisible: false
    property bool strictFiltering: true
    property var ignoreClasses: []
    property var ignoreProcesses: []
    property var ignoreTitles: []

    // Windows are published for every change to any of them, so the same list is given again when it is unaffected
    readonly property var last: ({ text: "", apps: [] })
    readonly property var apps: {
        const found = Taskbar.apps(Blood.state.windows ?? [], Blood.state.pins ?? [], shown)
        const text = JSON.stringify(found)
        if (text !== last.text) {
            last.text = text
            last.apps = found
        }
        return last.apps
    }
    // Icons are part of `apps`
    readonly property int iconRevision: 0
    readonly property bool peekAvailable: Blood.state.canPeek ?? false

    // Borderless games have no minimize box either, but are no dialogs. Minimized, they no longer cover the screen
    function isDialog(window) { return !window.canMinimize && !window.fullscreen && !window.minimized }
    function shown(window) {
        return window.title.trim() !== "" && window.process !== "" && !ignoreTitles.includes(window.title)
            && !ignoreClasses.includes(window.className) && !ignoreProcesses.includes(window.process)
            && !(strictFiltering && isDialog(window)) && !(onlyVisible && window.cloaked)
            && (screenName === "" || window.monitor === Blood.state.monitorHandles?.[screenName])
    }
    function send(name, id, more) { Blood.send("taskbar-" + name + " " + JSON.stringify(Object.assign({ id }, more))) }

    function activate(hwnd) { Blood.send("taskbar-toggle " + hwnd) }
    function focus(hwnd) { Blood.send("window-switch " + hwnd) }
    function close(hwnd) { Blood.send("window-close " + hwnd) }
    function launch(appId, args = "") { if (!appId.startsWith("window:")) send("launch", appId, { arguments: args }) }

    // Pins change here at once, or a dropped button would jump back until Blood answers
    function place(pin, index) {
        const pins = (Blood.state.pins ?? []).filter(other => other.id !== pin.id)
        pins.splice(index < 0 ? pins.length : index, 0, pin)
        Blood.state.pins = pins
    }
    function pin(appId, index = -1) {
        const app = apps.find(app => app.id === appId)
        if (!app || app.pinned || appId.startsWith("window:")) return
        place({ id: appId, name: jumpList(appId).name, icon: app.icon }, index)
        send("pin", appId, { index })
    }
    function unpin(appId) {
        Blood.state.pins = (Blood.state.pins ?? []).filter(pin => pin.id !== appId)
        send("unpin", appId)
    }
    function move(appId, index) {
        const pin = (Blood.state.pins ?? []).find(pin => pin.id === appId)
        if (!pin) return
        place(pin, index)
        send("move", appId, { index })
    }

    function jumpList(appId) {
        const app = apps.find(app => app.id === appId)
        return { name: app?.name || Blood.state.appNames?.[appId] || app?.windows[0]?.title || "",
            items: Taskbar.jumpList(appId, Blood.state) }
    }
    // The first window kept is the preview, which stays above the one shown. 0 ends Peek
    function peek(hwnd, keep) {
        Blood.send("taskbar-peek " + [hwnd].concat([0, 1].map(i => Blood.windowId(keep[i] ?? null))).join(" "))
    }
    function emptyRecycleBin() { Blood.send("bin-empty") }
}
