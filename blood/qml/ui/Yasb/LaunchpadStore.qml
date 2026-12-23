pragma Singleton
import QtQuick

// Start's apps and their order, shared so two bars never save over each other.
QtObject {
    id: root
    readonly property var found: Blood.state.startApps ?? null
    readonly property bool loading: found === null
    readonly property var apps: (found ?? []).map(app => Object.assign({}, app, { icon: file(app.icon) }))
    readonly property LaunchpadLayout layout: LaunchpadLayout {}
    property bool loaded: false

    onAppsChanged: update()
    Component.onCompleted: update()

    function file(path) {
        return path ? "file:///" + path.split("\\").map((part, i) => i ? encodeURIComponent(part) : part).join("/") : ""
    }
    // Before the first read every app looks uninstalled, and the saved order would be lost
    function update() {
        if (loading) return
        if (!loaded) {
            loaded = true
            // Lists from Blood are not JavaScript arrays
            layout.load(JSON.parse(JSON.stringify(Blood.state.launchpadSaved ?? {})))
        }
        layout.sync(apps.map(app => app.id))
    }
}
